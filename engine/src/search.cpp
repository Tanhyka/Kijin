// Kijin - Co Long Phuong engine. GPL-3.0.
// Search: Lazy SMP over a shared lockless TT; per worker iterative deepening PVS with
// aspiration, qsearch (captures), NMP, LMR, killers/history.
// Repetition: a move creating the 3rd occurrence loses for the mover (Dieu 4); if every legal
// move does so the node is a draw (Dieu 5, Thien Nhat Hoa) - same as the GUI referee.
#include "search.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <thread>

namespace kijin {

int stack_value(const Position& p, int s);  // eval.cpp

namespace {

// log-log late move reduction table (Stockfish/YaneuraOu style), tuned later by SPSA
struct LmrTable {
    int8_t r[64][256];
    LmrTable() {
        for (int d = 0; d < 64; ++d)
            for (int m = 0; m < 256; ++m)
                r[d][m] = int8_t(d < 1 || m < 1 ? 0 : std::lround(0.4 + std::log(double(d)) * std::log(double(m)) / 1.9));
    }
    const int8_t* operator[](int d) const { return r[d]; }
};
const LmrTable LMR;

int score_to_tt(int s, int ply) {
    if (s >= VALUE_MATE_BOUND) return s + ply;
    if (s <= -VALUE_MATE_BOUND) return s - ply;
    return s;
}
int score_from_tt(int s, int ply) {
    if (s >= VALUE_MATE_BOUND) return s - ply;
    if (s <= -VALUE_MATE_BOUND) return s + ply;
    return s;
}

}  // namespace

// ---------------------------------------------------------------- engine (shared state)

Engine::Engine() {
    set_hash_mb(64);
    set_threads(1);
}

Engine::~Engine() = default;

void Engine::set_threads(int n) {
    n = std::clamp(n, 1, 64);
    workers_.clear();
    for (int i = 0; i < n; ++i) workers_.push_back(std::make_unique<Worker>(this, i));
}

void Engine::set_hash_mb(int mb) {
    size_t n = 1;
    const size_t want = size_t(std::max(1, mb)) * 1024 * 1024 / sizeof(TTEntry);
    while (n * 2 <= want) n *= 2;
    tt_.reset(new TTEntry[n]);
    tt_mask_ = n - 1;
}

void Engine::clear_hash() {
    for (uint64_t i = 0; i <= tt_mask_; ++i) {
        tt_[i].keyx.store(0, std::memory_order_relaxed);
        tt_[i].data.store(0, std::memory_order_relaxed);
    }
    for (auto& w : workers_) w->clear_tables();
}

bool Engine::tt_probe(uint64_t key, TTData& out) const {
    const TTEntry& e = tt_[key & tt_mask_];
    const uint64_t d = e.data.load(std::memory_order_relaxed);
    const uint64_t kx = e.keyx.load(std::memory_order_relaxed);
    if (!d || (kx ^ d) != key) return false;
    out.move = Move(d & 0xFFFFFF);
    out.score = int((d >> 24) & 0xFFFF) - 32768;
    out.depth = int((d >> 40) & 0xFF);
    out.bound = int((d >> 48) & 3);
    return out.bound != 0;
}

void Engine::tt_store(uint64_t key, Move m, int score, int depth, int bound, int ply) {
    TTEntry& e = tt_[key & tt_mask_];
    TTData old;
    if (tt_probe(key, old)) {
        if (old.depth > depth + 2 && bound != 3) return;
        if (m == MOVE_NONE) m = old.move;
    }
    const uint64_t d = uint64_t(m & 0xFFFFFF) | (uint64_t(uint16_t(score_to_tt(score, ply) + 32768)) << 24) |
                       (uint64_t(std::clamp(depth, 0, 255)) << 40) | (uint64_t(bound & 3) << 48);
    e.data.store(d, std::memory_order_relaxed);
    e.keyx.store(key ^ d, std::memory_order_relaxed);
}

uint64_t Engine::total_nodes() const {
    uint64_t n = 0;
    for (auto& w : workers_) n += w->nodes.load(std::memory_order_relaxed);
    return n;
}

void Engine::check_time() {
    if (node_limit_ && total_nodes() >= node_limit_) stop = true;
    if (!time_limited_) return;
    const int64_t ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start_).count();
    if (ms >= hard_ms_) stop = true;
}

// ---------------------------------------------------------------- worker

namespace {
constexpr int HIST_MAX = 16384;
// gravity update: v moves toward +-HIST_MAX, stays bounded
template <class T>
inline void hist_update(T& v, int bonus) {
    bonus = std::clamp(bonus, -HIST_MAX, HIST_MAX);
    v = T(int(v) + bonus - int(v) * std::abs(bonus) / HIST_MAX);
}
inline int stat_bonus(int depth) { return std::min(32 * depth * depth + 64 * depth, 2400); }
constexpr int KING_SEE = 100000;  // the king captures last (a recapture of it is illegal anyway)
}  // namespace

Worker::Worker(Engine* e, int id) : eng_(e), id_(id), cont_(new int16_t[size_t(PIDX) * PIDX]) { clear_tables(); }

void Worker::clear_tables() {
    std::memset(history_, 0, sizeof history_);
    std::memset(killers_, 0, sizeof killers_);
    std::memset(caphist_, 0, sizeof caphist_);
    std::memset(corr_hand_, 0, sizeof corr_hand_);
    std::memset(corr_prev_, 0, sizeof corr_prev_);
    std::memset(excluded_, 0, sizeof excluded_);
    std::memset(cont_.get(), 0, sizeof(int16_t) * size_t(PIDX) * PIDX);
}

int Worker::hand_index() const {
    uint32_t h = pos_.res[0][0] | (pos_.res[0][1] << 1) | (pos_.res[1][0] << 2) | (pos_.res[1][1] << 3);
    for (int c = 0; c < 2; ++c)
        for (int t = 1; t < NPT; ++t) h = h * 0x9E3779B1u + pos_.pris[c][t] + 1;
    return int((h ^ (h >> 15)) & (CORR_N - 1));
}

int Worker::see_rec(int d, int n) {
    // gain for the side to move from continuing the exchange on d (0 = stop capturing)
    if (n >= 12) return 0;
    const int us = pos_.stm;
    BB att = pos_.attackers_to(d, us);
    while (att) {
        int bs = -1, bv = 0;
        for (BB a = att; a;) {
            const int s = a.pop_lsb();
            const int t = pt(pos_.top(s));
            const int v = t == VUONG ? KING_SEE : piece_value(t);
            if (bs < 0 || v < bv) { bs = s; bv = v; }
        }
        att.reset(bs);
        const int captured = stack_value(pos_, d);
        Undo u;
        pos_.make(mk_move(MK_SINGLE, bs, d, pt(pos_.top(bs)), 0, 0), u);
        if (pos_.in_check(us)) {  // illegal recapture: try the next attacker
            pos_.unmake(u);
            continue;
        }
        const int v = captured - see_rec(d, n + 1);
        pos_.unmake(u);
        return std::max(0, v);
    }
    return 0;
}

int Worker::see(Move m) {
    const int d = mv_dst(m), k = mv_kind(m);
    if ((k != MK_SINGLE && k != MK_TEAM) || !pos_.h[d] || pc(pos_.top(d)) == pos_.stm) return 0;
    const int captured = stack_value(pos_, d);
    Undo u;
    pos_.make(m, u);
    const int v = captured - see_rec(d, 1);
    pos_.unmake(u);
    return v;
}

void Worker::prepare(const Position& root) {
    pos_ = root;
    keys_[0] = root.key;
    nodes = 0;
    root_best = MOVE_NONE;
    completed_depth = 0;
    completed_score = 0;
    completed_move = MOVE_NONE;
    std::memset(killers_, 0, sizeof killers_);
    for (auto& a : history_)
        for (auto& b : a)
            for (auto& v : b) v /= 4;
}

int Worker::occurrences(uint64_t key, int ply) const {
    // occurrences of `key` if it is reached at ply+1: game history + current search path + itself
    int n = 1;
    auto it = eng_->game_counts.find(key);
    if (it != eng_->game_counts.end()) n += it->second;
    for (int i = 1; i <= ply; ++i)
        if (keys_[i] == key) ++n;
    return n;
}

int Worker::mate1_score(int ply) {
    // Side to move (not in check) mates in one with a move that does not create a 3rd occurrence
    // (Dieu 4 is decided before checkmate): returns VALUE_MATE - (ply + 1), else 0.
    const Move m = pos_.mate1ply();
    if (m == MOVE_NONE) return 0;
    Undo u;
    pos_.make(m, u);
    const bool rep = occurrences(pos_.key, ply) >= 3;
    pos_.unmake(u);
    if (rep) return 0;
    mate1_move_ = m;
    return VALUE_MATE - (ply + 1);
}

#define KIJIN_TICK()                                                   \
    do {                                                                 \
        uint64_t nn = nodes.fetch_add(1, std::memory_order_relaxed) + 1; \
        if (id_ == 0 && (nn & 1023) == 0) eng_->check_time();            \
        if (eng_->stop.load(std::memory_order_relaxed)) return 0;        \
    } while (0)

#define KIJIN_STOPPED() (eng_->stop.load(std::memory_order_relaxed))

int Worker::qsearch(int alpha, int beta, int ply, int qd) {
    KIJIN_TICK();
    if (ply >= MAX_PLY) return evaluate(pos_);
    const int us = pos_.stm;
    const bool in_check = pos_.in_check(us);
    Undo u;

    if (in_check) {
        MoveList ml;
        pos_.gen_legal(ml);
        if (ml.n == 0) return -VALUE_MATE + ply;
        if (qd >= 6) return evaluate(pos_);
        int best = -VALUE_INF, non_rep = 0;
        for (int i = 0; i < ml.n; ++i) {
            pos_.make(ml.m[i], u);
            if (occurrences(pos_.key, ply) >= 3) {
                pos_.unmake(u);
                best = std::max(best, -VALUE_MATE + ply + 1);
                continue;
            }
            ++non_rep;
            keys_[ply + 1] = pos_.key;
            const int s = -qsearch(-beta, -alpha, ply + 1, qd + 1);
            pos_.unmake(u);
            if (KIJIN_STOPPED()) return 0;
            if (s > best) {
                best = s;
                if (s > alpha) {
                    alpha = s;
                    if (s >= beta) break;
                }
            }
        }
        return non_rep ? best : 0;
    }

    // (no mate1ply here: at every qsearch entry it cost ~30 % NPS in positions with full hands;
    // the main search still runs it on TT misses)

    const int stand = evaluate(pos_);
    if (stand >= beta) return stand;
    if (stand > alpha) alpha = stand;
    if (qd >= 10) return stand;
    int best = stand;

    MoveList ps;
    pos_.gen_pseudo(ps);
    Move caps[512];
    int val[512], n = 0;
    for (int i = 0; i < ps.n && n < 512; ++i) {
        const Move m = ps.m[i];
        const int k = mv_kind(m);
        if ((k != MK_SINGLE && k != MK_TEAM) || mv_rot(m) != 0) continue;
        const int d = mv_dst(m);
        if (!pos_.h[d] || pc(pos_.top(d)) == us) continue;
        const int cv = stack_value(pos_, d);
        if (stand + cv + 200 <= alpha) continue;  // delta pruning
        caps[n] = m;
        val[n++] = cv * 16 - piece_value(mv_ptype(m));
    }
    for (int i = 0; i < n; ++i) {
        int bi = i;
        for (int j = i + 1; j < n; ++j)
            if (val[j] > val[bi]) bi = j;
        std::swap(caps[i], caps[bi]);
        std::swap(val[i], val[bi]);
        if (see(caps[i]) < 0) continue;  // losing exchange
        pos_.make(caps[i], u);
        if (pos_.in_check(us) || occurrences(pos_.key, ply) >= 3) {
            pos_.unmake(u);
            continue;
        }
        keys_[ply + 1] = pos_.key;
        const int s = -qsearch(-beta, -alpha, ply + 1, qd + 1);
        pos_.unmake(u);
        if (KIJIN_STOPPED()) return 0;
        if (s > best) {
            best = s;
            if (s > alpha) {
                alpha = s;
                if (s >= beta) break;
            }
        }
    }
    return best;
}

int Worker::search(int alpha, int beta, int depth, int ply, bool pv_node) {
    KIJIN_TICK();
    const int us = pos_.stm;
    const bool in_check = pos_.in_check(us);
    if (depth <= 0 && !in_check) return qsearch(alpha, beta, ply, 0);
    if (depth <= 0) depth = 1;
    if (ply >= MAX_PLY) return evaluate(pos_);

    if (ply > 0) {
        alpha = std::max(alpha, -VALUE_MATE + ply);
        beta = std::min(beta, VALUE_MATE - ply - 1);
        if (alpha >= beta) return alpha;
    }

    const Move excluded = excluded_[ply];  // singular search: same node without this move
    Move tt_move = MOVE_NONE;
    TTData tte;
    const bool tt_hit = eng_->tt_probe(pos_.key, tte);
    if (tt_hit) {
        tt_move = tte.move;
        if (!pv_node && excluded == MOVE_NONE && tte.depth >= depth) {
            const int s = score_from_tt(tte.score, ply);
            if (tte.bound == 3 || (tte.bound == 2 && s >= beta) || (tte.bound == 1 && s <= alpha)) return s;
        }
    }

    // mate in one (only on a TT miss: a stored entry means this node was already tried)
    if (ply > 0 && !in_check && !tt_hit && excluded == MOVE_NONE) {
        const int s = mate1_score(ply);
        if (s) {
            eng_->tt_store(pos_.key, mate1_move_, s, depth + 6, 3, ply);
            return s;
        }
    }

    // static eval + correction history (learned residual of search result vs static eval)
    const int hidx = hand_index();
    const int prev_idx = ply >= 1 ? cidx_[ply - 1] : -1;
    int static_eval = -VALUE_INF;
    if (!in_check) {
        const int corr = (corr_hand_[us][hidx] + (prev_idx >= 0 ? corr_prev_[us][prev_idx] : 0)) / 32;
        static_eval = std::clamp(evaluate(pos_) + corr, -VALUE_MATE_BOUND + 1, VALUE_MATE_BOUND - 1);
    }
    if (!pv_node && !in_check && excluded == MOVE_NONE && depth <= 3 && std::abs(beta) < VALUE_MATE_BOUND &&
        static_eval - 140 * depth >= beta)
        return static_eval;

    // mate threat (Gikou style): passing the turn lets the opponent mate -> no move-count / futility
    // pruning and no LMR at this node
    bool threat = false;
    if (!pv_node && !in_check && excluded == MOVE_NONE && ply > 0 && depth >= 3 && static_eval >= beta &&
        !pos_.reserve_pending(us) && std::abs(beta) < VALUE_MATE_BOUND) {
        const int R = 2 + depth / 4;
        pos_.do_null();
        keys_[ply + 1] = pos_.key;
        cidx_[ply] = -1;
        const int s = -search(-beta, -beta + 1, depth - 1 - R, ply + 1, false);
        pos_.undo_null();
        if (KIJIN_STOPPED()) return 0;
        if (s >= beta) return s >= VALUE_MATE_BOUND ? beta : s;
        if (s <= -VALUE_MATE_BOUND) threat = true;
    }

    const int orig_alpha = alpha;
    int best = -VALUE_INF, move_count = 0, non_rep = 0, legal_total = 0;
    Move best_move = MOVE_NONE;
    Undo u;
    bool cut = false;
    // continuation history rows of the moves at ply-1 and ply-2
    int16_t* c1 = ply >= 1 && cidx_[ply - 1] >= 0 ? &cont_[size_t(cidx_[ply - 1]) * PIDX] : nullptr;
    int16_t* c2 = ply >= 2 && cidx_[ply - 2] >= 0 ? &cont_[size_t(cidx_[ply - 2]) * PIDX] : nullptr;
    auto pidx = [us](Move m) { return (us * NPT + mv_ptype(m)) * NSQ + mv_dst(m); };
    auto hist_from = [](Move m) { return mv_kind(m) == MK_DROP ? NSQ + mv_ptype(m) : mv_src(m); };
    auto quiet_stat = [&](Move m) {
        const int pi = pidx(m);
        return history_[us][hist_from(m)][mv_dst(m)] + (c1 ? c1[pi] : 0) + (c2 ? c2[pi] : 0);
    };
    Move quiets_tried[64], caps_tried[32];
    int8_t caps_type[32];
    int n_quiets = 0, n_caps = 0;
    Move see_m[256];
    int see_v[256], n_see = 0;  // SEE of this phase's captures (looked up for pruning)
    // Staged generation: board moves, then drops (drops first if the TT move is a drop). When every
    // quiet non-checking drop would be pruned anyway, only drops that may give check are generated.
    // phase A = board moves + drops that may check; phase B = quiet drops (A first unless the TT move is a quiet drop)
    const bool drops_first = tt_move != MOVE_NONE && mv_kind(tt_move) == MK_DROP && !pos_.may_give_check(tt_move);
    MoveList ml;
    uint64_t keyed[4096];
    constexpr int LAZY = 6;
    const bool root_list = ply == 0 && !eng_->root_moves.empty();  // filtered, pre-scored root moves
    for (int phase = 0; phase < 2 && !cut; ++phase) {
        const bool board_phase = (phase == 0) != drops_first;
        int what = board_phase ? (GEN_BOARD | GEN_CHECK_DROPS) : GEN_QUIET_DROPS;
        if (root_list) {  // one phase with every move, so the root order is global
            if (phase == 1) break;
            what = GEN_ALL;
        }
        if (!board_phase && !pv_node && !in_check && !threat && move_count > 0 && std::abs(alpha) < VALUE_MATE_BOUND && best > -VALUE_MATE_BOUND &&
            ((depth <= 5 && move_count >= 3 + depth * depth * 2) || (depth <= 3 && static_eval + 120 + 130 * depth <= alpha))) {
            // every quiet drop would be pruned: skip generating them
            for (int t = 0; t < NPT; ++t)
                if (pos_.pris[us][t]) { ++non_rep; break; }  // pruned legal drops exist
            continue;
        }
        pos_.gen_legal(ml, what);
        legal_total += ml.n;
        int sc[4096];
        if (root_list) {  // keep only the allowed root moves (ordered like any other node)
            int n = 0;
            for (int i = 0; i < ml.n; ++i) {
                int rs;
                if (eng_->root_lookup(ml.m[i], rs)) ml.m[n++] = ml.m[i];
            }
            ml.n = n;
        }
        n_see = 0;
        for (int i = 0; i < ml.n; ++i) {
            const Move m = ml.m[i];
            const int k = mv_kind(m), d = mv_dst(m);
            const bool is_cap = (k == MK_SINGLE || k == MK_TEAM) && pos_.h[d] && pc(pos_.top(d)) != us;
            int s;
            if (is_cap) {
                // good captures (SEE >= 0) first, losing captures after every quiet move
                const int sv = n_see < 256 ? see(m) : 0;
                if (n_see < 256) { see_m[n_see] = m; see_v[n_see++] = sv; }
                const int mvv = stack_value(pos_, d) * 16 - piece_value(mv_ptype(m)) + caphist_[pidx(m)][pt(pos_.top(d))] / 8;
                s = (sv >= 0 ? (1 << 28) : -(1 << 27)) + mvv;
            }
            if (m == tt_move) s = 1 << 30;
            else if (is_cap) {}
            else if (m == killers_[ply][0]) s = (1 << 27) + 2;
            else if (m == killers_[ply][1]) s = (1 << 27) + 1;
            else if (k == MK_DROP) s = quiet_stat(m) + (pos_.may_give_check(m) ? (1 << 26) : 0);
            else s = quiet_stat(m) - (mv_rot(m) ? 8 : 0);
            sc[i] = s;
        }

        for (int i = 0; i < ml.n; ++i) keyed[i] = (uint64_t(uint32_t(sc[i] + (1 << 30))) << 32) | ml.m[i];
        for (int i = 0; i < ml.n; ++i) {
            if (i < LAZY) {
                int bi = i;
                for (int j = i + 1; j < ml.n; ++j)
                    if (keyed[j] > keyed[bi]) bi = j;
                std::swap(keyed[i], keyed[bi]);
            } else if (i == LAZY) {
                std::sort(keyed + i, keyed + ml.n, [](uint64_t x, uint64_t y) { return x > y; });
            }
            const Move m = Move(keyed[i] & 0xFFFFFFFF);
            if (m == excluded) {
                ++non_rep;  // it exists (searched by the caller)
                continue;
            }
            const int d = mv_dst(m);
            const bool capture = (mv_kind(m) == MK_SINGLE || mv_kind(m) == MK_TEAM) && pos_.h[d] && pc(pos_.top(d)) != us;

            const bool quiet = !capture && m != tt_move && m != killers_[ply][0] && m != killers_[ply][1];
            const bool maybe_check = pos_.may_give_check(m);
            // late-move and futility pruning of quiet, non-checking moves near the leaves
            if (!pv_node && !in_check && !threat && move_count > 0 && quiet && !maybe_check && std::abs(alpha) < VALUE_MATE_BOUND &&
                best > -VALUE_MATE_BOUND) {  // never prune while every move so far loses (mate scores stay sound)
                const bool lmp = depth <= 5 && move_count >= 3 + depth * depth * 2;
                const bool futile = depth <= 3 && static_eval + 120 + 130 * depth <= alpha;
                if (lmp || futile) {
                    ++non_rep;  // a legal alternative exists (repetition status not needed for pruning)
                    continue;
                }
            }
            // SEE pruning of losing captures near the leaves
            if (!pv_node && !in_check && !threat && capture && m != tt_move && move_count > 0 && depth <= 4 && !maybe_check &&
                best > -VALUE_MATE_BOUND && std::abs(alpha) < VALUE_MATE_BOUND) {
                int sv = 0;
                for (int j = 0; j < n_see; ++j)
                    if (see_m[j] == m) { sv = see_v[j]; break; }
                if (sv < -150 * depth) {
                    ++non_rep;
                    continue;
                }
            }
            const int captured_type = capture ? pt(pos_.top(d)) : 0;

            // singular extension (YaneuraOu/Stockfish): if every other move fails low against a
            // margin below the TT score, the TT move is singular -> extend; multi-cut if not.
            int ext = 0;
            if (m == tt_move && excluded == MOVE_NONE && ply > 0 && depth >= 6 && tt_hit && tte.depth >= depth - 3 &&
                (tte.bound & 2) && std::abs(tte.score) < VALUE_MATE_BOUND) {
                const int tts = score_from_tt(tte.score, ply);
                const int sbeta = tts - 2 * depth;
                excluded_[ply] = m;
                const int v = search(sbeta - 1, sbeta, (depth - 1) / 2, ply, false);
                excluded_[ply] = MOVE_NONE;
                if (KIJIN_STOPPED()) return 0;
                if (v < sbeta) ext = (!pv_node && v < sbeta - 40 && ply < 16) ? 2 : 1;
                else if (sbeta >= beta) return sbeta;  // multi-cut
                else if (tts >= beta) ext = -1;
            }

            pos_.make(m, u);
            if (occurrences(pos_.key, ply) >= 3) {
                pos_.unmake(u);
                const int s = -VALUE_MATE + ply + 1;  // Thien Nhat Thu: mover loses
                if (s > best) {
                    best = s;
                    best_move = m;
                }
                continue;
            }
            const bool gives_check = maybe_check && pos_.in_check(pos_.stm);
            ++non_rep;
            ++move_count;
            keys_[ply + 1] = pos_.key;
            cidx_[ply] = pidx(m);
            const int check_ext = gives_check && ply < 2 * depth + 4 ? 1 : 0;
            const int new_depth = depth - 1 + (ext > 0 ? std::max(ext, check_ext) : ext + check_ext);
            int s;
            if (move_count == 1) {
                s = -search(-beta, -alpha, new_depth, ply + 1, pv_node);
            } else {
                int r = 0;
                if (depth >= 3 && move_count > 2 && quiet && !in_check && !threat && best > -VALUE_MATE_BOUND) {
                    r = LMR[std::min(depth, 63)][std::min(move_count, 255)];
                    if (pv_node) --r;
                    if (gives_check) --r;
                    r -= quiet_stat(m) / 12000;  // history: well-behaved moves are reduced less
                    r = std::clamp(r, 0, new_depth - 1);
                }
                s = -search(-alpha - 1, -alpha, new_depth - r, ply + 1, false);
                if (s > alpha && r > 0) s = -search(-alpha - 1, -alpha, new_depth, ply + 1, false);
                if (s > alpha && s < beta && pv_node) s = -search(-beta, -alpha, new_depth, ply + 1, true);
            }
            pos_.unmake(u);
            if (KIJIN_STOPPED()) return 0;

            if (s > best) {
                best = s;
                best_move = m;
                if (s > alpha) {
                    alpha = s;
                    if (ply == 0) root_best = m;
                    if (s >= beta) {
                        const int bonus = stat_bonus(depth);
                        if (!capture) {
                            if (killers_[ply][0] != m) {
                                killers_[ply][1] = killers_[ply][0];
                                killers_[ply][0] = m;
                            }
                            auto upd = [&](Move q, int b) {
                                hist_update(history_[us][hist_from(q)][mv_dst(q)], b);
                                const int pi = pidx(q);
                                if (c1) hist_update(c1[pi], b);
                                if (c2) hist_update(c2[pi], b);
                            };
                            upd(m, bonus);
                            for (int j = 0; j < n_quiets; ++j) upd(quiets_tried[j], -bonus);
                        } else {
                            hist_update(caphist_[pidx(m)][captured_type], bonus);
                        }
                        // captures tried before the cutoff move failed to refute
                        for (int j = 0; j < n_caps; ++j) hist_update(caphist_[pidx(caps_tried[j])][caps_type[j]], -bonus);
                        cut = true;
                        break;
                    }
                }
            }
            if (capture) {
                if (n_caps < 32) { caps_tried[n_caps] = m; caps_type[n_caps++] = int8_t(captured_type); }
            } else if (n_quiets < 64) {
                quiets_tried[n_quiets++] = m;
            }
        }
    }
    if (legal_total == 0) return -VALUE_MATE + ply;  // checkmate or PAT: side to move loses
    if (non_rep == 0) {
        best = 0;  // Thien Nhat Hoa: every legal move repeats a 3rd time
        if (ply == 0) root_best = best_move;
    }
    if (excluded != MOVE_NONE) return best;  // singular search: no TT store, no correction update
    const int bound = best >= beta ? 2 : (best > orig_alpha ? 3 : 1);
    // correction history: learn the residual (search result - static eval) when the bound agrees
    if (!in_check && std::abs(best) < VALUE_MATE_BOUND) {
        const int bd = best_move != MOVE_NONE ? mv_dst(best_move) : -1;
        const bool best_cap = bd >= 0 && (mv_kind(best_move) == MK_SINGLE || mv_kind(best_move) == MK_TEAM) && pos_.h[bd] &&
                              pc(pos_.top(bd)) != us;
        if (!best_cap && !(bound == 2 && best <= static_eval) && !(bound == 1 && best >= static_eval)) {
            const int b = std::clamp((best - static_eval) * 2 * depth, -4096, 4096);
            hist_update(corr_hand_[us][hidx], b);
            if (prev_idx >= 0) hist_update(corr_prev_[us][prev_idx], b);
        }
    }
    eng_->tt_store(pos_.key, best_move, best, depth, bound, ply);
    return best;
}

void Worker::iterate(int max_depth, bool) {
    // helper thread: plain iterative deepening; odd helpers start one ply deeper for diversity
    int best_score = 0;
    for (int d = 1 + (id_ & 1); d <= max_depth; ++d) {
        int s;
        if (d >= 5 && std::abs(best_score) < VALUE_MATE_BOUND) {
            int delta = 60 + 10 * (id_ % 3);
            int a = best_score - delta, b = best_score + delta;
            while (true) {
                s = search(a, b, d, 0, true);
                if (KIJIN_STOPPED()) return;
                if (s <= a) a = std::max(-VALUE_INF, a - delta * 3);
                else if (s >= b) b = std::min(VALUE_INF, b + delta * 3);
                else break;
                delta *= 3;
            }
        } else {
            s = search(-VALUE_INF, VALUE_INF, d, 0, true);
        }
        if (KIJIN_STOPPED()) return;
        best_score = s;
        completed_depth = d;
        completed_score = s;
        completed_move = root_best;
    }
}

// ---------------------------------------------------------------- root driver

bool Engine::root_lookup(Move m, int& score) const {
    auto it = std::lower_bound(root_moves.begin(), root_moves.end(), std::make_pair(m, -VALUE_INF - 1));
    if (it == root_moves.end() || it->first != m) return false;
    score = it->second;
    return true;
}

std::vector<Move> Engine::extract_pv(Move first) {
    std::vector<Move> pv;
    Position p = root;
    Undo u;
    Move m = first;
    std::vector<uint64_t> seen;
    while (m != MOVE_NONE && pv.size() < 32) {
        MoveList ml;
        p.gen_legal(ml);
        bool ok = false;
        for (int i = 0; i < ml.n; ++i)
            if (ml.m[i] == m) ok = true;
        if (!ok) break;
        pv.push_back(m);
        p.make(m, u);
        if (std::find(seen.begin(), seen.end(), p.key) != seen.end()) break;
        seen.push_back(p.key);
        TTData e;
        m = tt_probe(p.key, e) ? e.move : MOVE_NONE;
    }
    return pv;
}

Move Engine::think(const Limits& lim, const std::function<void(const SearchInfo&)>& on_info, int* score_out) {
    stop = false;
    node_limit_ = lim.nodes;
    start_ = std::chrono::steady_clock::now();
    const int us = root.stm;
    int64_t soft = 0;
    time_limited_ = false;
    if (!lim.infinite) {
        if (lim.movetime > 0) {
            hard_ms_ = std::max<int64_t>(5, lim.movetime - move_overhead_ms);
            soft = hard_ms_;
            time_limited_ = true;
        } else if (lim.time[us] >= 0) {
            const int64_t t = lim.time[us], b = lim.period[us], inc = lim.inc[us];
            if (t > 0) {
                soft = t / 30 + inc + b - move_overhead_ms;
                hard_ms_ = std::min<int64_t>(t / 4 + inc + b - move_overhead_ms, t + b - move_overhead_ms);
            } else {
                soft = hard_ms_ = b + inc - move_overhead_ms;
            }
            hard_ms_ = std::max<int64_t>(5, hard_ms_);
            soft = std::clamp<int64_t>(soft, 5, hard_ms_);
            time_limited_ = true;
        }
    }
    for (auto& w : workers_) w->prepare(root);
    Worker& main = *workers_[0];

    Position rp = root;
    MoveList ml;
    rp.gen_legal(ml);
    root_moves.clear();
    if (ml.n == 0) return MOVE_NONE;
    main.root_best = ml.m[0];

    // Root filter: drop root moves that create a 3rd repetition (Dieu 4) or let the opponent mate
    // in one, when another move does neither. Only mate1ply per move (~1 us): a -qsearch per root
    // move was far too slow with full hands (thousands of drops; no iteration finished at 150 ms).
    int n_root = ml.n;
    {
        std::vector<std::pair<int, Move>> scored;
        scored.reserve(ml.n);
        Undo u;
        for (int i = 0; i < ml.n && !stop; ++i) {
            const Move m = ml.m[i];
            main.pos_.make(m, u);
            int s = 0;
            if (main.occurrences(main.pos_.key, 0) >= 3) s = -VALUE_MATE + 1;  // Dieu 4: mover loses
            else if (!main.pos_.in_check(main.pos_.stm)) {
                main.keys_[1] = main.pos_.key;
                const int ms = main.mate1_score(1);
                if (ms) s = -ms;
            }
            main.pos_.unmake(u);
            scored.push_back({s, m});
        }
        if (!stop) {
            bool any_safe = false;
            for (const auto& sm : scored) any_safe |= sm.first > -VALUE_MATE_BOUND;
            for (const auto& [s, m] : scored)
                if (!any_safe || s > -VALUE_MATE_BOUND) root_moves.push_back({m, s});
            main.root_best = root_moves.front().first;
            n_root = int(root_moves.size());
            std::sort(root_moves.begin(), root_moves.end());
        }
    }

    std::vector<std::thread> helpers;
    const int max_depth = lim.depth;
    for (size_t i = 1; i < workers_.size(); ++i)
        helpers.emplace_back([this, i, max_depth]() { workers_[i]->iterate(max_depth, false); });

    Move best = main.root_best;
    int best_score = 0;
    for (int d = 1; d <= max_depth; ++d) {
        int s;
        if (d >= 5 && std::abs(best_score) < VALUE_MATE_BOUND) {
            int delta = 60;
            int a = best_score - delta, b = best_score + delta;
            while (true) {
                s = main.search(a, b, d, 0, true);
                if (stop) break;
                if (s <= a) a = std::max(-VALUE_INF, a - delta * 3);
                else if (s >= b) b = std::min(VALUE_INF, b + delta * 3);
                else break;
                delta *= 3;
            }
        } else {
            s = main.search(-VALUE_INF, VALUE_INF, d, 0, true);
        }
        if (stop) {
            best = main.root_best;  // best move found so far in the partial iteration
            break;
        }
        best = main.root_best;
        best_score = s;
        main.completed_depth = d;
        const int64_t ms =
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start_).count();
        if (on_info) on_info(SearchInfo{d, s, total_nodes(), ms, extract_pv(best)});
        if (n_root == 1 && time_limited_) break;
        if (time_limited_ && ms * 2 > soft) break;
        if (std::abs(s) >= VALUE_MATE_BOUND && d > (VALUE_MATE - std::abs(s)) + 2) break;
        if (node_limit_ && total_nodes() >= node_limit_) break;
    }
    stop = true;
    for (auto& t : helpers) t.join();
    // a helper that completed a deeper iteration with a better score overrides the main thread
    for (size_t i = 1; i < workers_.size(); ++i) {
        const Worker& w = *workers_[i];
        if (w.completed_depth > main.completed_depth && w.completed_score > best_score && w.completed_move != MOVE_NONE) {
            best = w.completed_move;
            best_score = w.completed_score;
        }
    }
    if (score_out) *score_out = best_score;
    return best;
}

}  // namespace kijin
