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

// Quiet (non-checking) drop that creates a concrete threat which leaf pruning would hide (loss analysis
// 2026-12-02: forking / stack-attacking drops and drops next to the king were never searched near the
// leaves). True if the drop lands within Chebyshev distance 2 of the enemy king, attacks >= 2 enemy
// stacks (fork) or attacks an undefended enemy stack of height >= 2 - unless the dropped piece simply
// hangs (square attacked by the opponent and not defended by us). Prelude reserve drops never qualify.
constexpr int THREAT_DROPS_MAX = 8;  // per node: such drops are the CLP branching-factor problem
bool threat_drop(const Position& p, Move m) {
    if (mv_kind(m) != MK_DROP || mv_reserve(m)) return false;
    const int us = p.stm, them = other(us), d = mv_dst(m);
    if (p.attacked(d, them) && !p.attacked(d, us)) return false;
    const int k = p.ksq[them];
    if (k >= 0 && std::max(std::abs(d / 9 - k / 9), std::abs(d % 9 - k % 9)) <= 2) return true;
    const BB hit = p.targets_of(mkpiece(mv_ptype(m), us, mv_facing(m)), d) & p.occ[them];
    if (hit.popcount() >= 2) return true;
    for (BB b = hit; b;) {
        const int s = b.pop_lsb();
        if (p.h[s] >= 2 && !p.attacked(s, them)) return true;
    }
    return false;
}
}  // namespace

Worker::Worker(Engine* e, int id)
    : nn_acc_(new nnue::AccStack), eng_(e), id_(id), cont_(new int16_t[size_t(PIDX) * PIDX]) {
    clear_tables();
}

NnueSearchCheck g_nncheck;

int Worker::eval_at(int ply) {
    if (!net_) {
        if (g_nncheck.on.load(std::memory_order_relaxed) && nnue::active()) g_nncheck.net_mismatch.fetch_add(1);  // HCE inside a NNUE search
        return evaluate(pos_);
    }
    const int v = nn_acc_->evaluate(ply, *net_, pos_);
    // residual net (KJNNUE2): + HCE; a static score must never look like a mate score (K-10)
    const int fin = nnue::final_eval(*net_, pos_, v);
    if (g_nncheck.on.load(std::memory_order_relaxed)) nn_debug_check(ply, v, fin);
    return fin;
}

void Worker::nn_debug_check(int ply, int v, int fin) {
    NnueSearchCheck& c = g_nncheck;
    c.evals.fetch_add(1, std::memory_order_relaxed);
    if (id_ > 0) c.helper_evals.fetch_add(1, std::memory_order_relaxed);
    if (in_qs_) c.qs_evals.fetch_add(1, std::memory_order_relaxed);
    if (null_ply_ >= 0 && null_ply_ <= ply) c.after_null.fetch_add(1, std::memory_order_relaxed);
    if (net_ != nnue::active()) c.net_mismatch.fetch_add(1);
    // perspective: every ply (moves and null moves alike) flips the side to move
    if (pos_.stm != (root_stm_ ^ (ply & 1))) c.stm_mismatch.fetch_add(1);
    if (pos_.key != pos_.compute_key()) c.key_mismatch.fetch_add(1);
    const int full = nnue::evaluate_full(*net_, pos_);
    if (v != full || v != nnue::evaluate_full(*net_, pos_, true)) c.eval_mismatch.fetch_add(1);
    // final value: plain net = network output; residual net = HCE evaluate() of this very position + output
    const int want = std::clamp(net_->residual ? evaluate(pos_) + full : full, -(VALUE_MATE_BOUND - 1), VALUE_MATE_BOUND - 1);
    if (fin != want) c.final_mismatch.fetch_add(1);
    if (net_->residual) c.residual_evals.fetch_add(1, std::memory_order_relaxed);
    alignas(64) int16_t ref[nnue::FT_OUT];
    for (int persp = 0; persp < 2; ++persp) {
        nnue::refresh_acc(*net_, pos_, persp, ref);
        if (std::memcmp(ref, nn_acc_->acc(ply, *net_, persp), sizeof ref) != 0) { c.acc_mismatch.fetch_add(1); break; }
    }
    if (std::abs(v) >= VALUE_MATE_BOUND) c.clamp_hits.fetch_add(1);
}

void Worker::clear_tables() {
    std::memset(history_, 0, sizeof history_);
    std::memset(killers_, 0, sizeof killers_);
    std::memset(caphist_, 0, sizeof caphist_);
    std::memset(cont_.get(), 0, sizeof(int16_t) * size_t(PIDX) * PIDX);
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
    // The recapture can win at most the value of what just landed on d, so a victim worth at least
    // the mover cannot lose material: only the sign (and "not below -150*depth") is ever used (P2.3).
    const int mover = k == MK_TEAM ? stack_value(pos_, mv_src(m)) : piece_value(mv_ptype(m));
    if (captured >= mover) return captured - mover;
    Undo u;
    pos_.make(m, u);
    const int v = captured - see_rec(d, 1);
    pos_.unmake(u);
    return v;
}

void Worker::prepare(const Position& root) {
    pos_ = root;
    keys_[0] = root.key;
    net_ = nnue::active();
    if (net_) nn_acc_->refresh(0, *net_, pos_);
    root_stm_ = root.stm;
    in_qs_ = false;
    null_ply_ = -1;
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
    if (eng_->game_bloom_[(key >> 6) & 63] >> (key & 63) & 1) {  // most keys are not in the game history
        auto it = eng_->game_counts.find(key);
        if (it != eng_->game_counts.end()) n += it->second;
    }
    // the key contains the side to move, so only every second ancestor can match (P3: a null move
    // in the path shifts the parity; such "repetitions" are artefacts anyway, see D-03)
    for (int i = ply - 1; i >= 1; i -= 2)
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
        if (id_ == 0 && (nn & eng_->tick_mask_) == 0) eng_->check_time(); \
        if (eng_->stop.load(std::memory_order_relaxed)) return 0;        \
    } while (0)

#define KIJIN_STOPPED() (eng_->stop.load(std::memory_order_relaxed))

int Worker::qsearch(int alpha, int beta, int ply, int qd) {
    KIJIN_TICK();
    if (ply >= MAX_PLY) return eval_at(ply);
    const int us = pos_.stm;
    const bool in_check = pos_.in_check(us);
    Undo u;

    // P3: qsearch results share the main TT (stored with depth 0); used for cutoffs in null-window nodes
    TTData qtt;
    const bool q_hit = eng_->tt_probe(pos_.key, qtt);
    const bool q_deeper = q_hit && qtt.depth > 0;  // never overwrite a real search entry with a qsearch one
    if (q_hit && beta - alpha == 1) {
        const int ts = score_from_tt(qtt.score, ply);
        if (qtt.bound == 3 || (qtt.bound == 2 && ts >= beta) || (qtt.bound == 1 && ts <= alpha)) return ts;
    }
    const int q_orig_alpha = alpha;
    Move q_best_move = MOVE_NONE;

    if (in_check) {
        MoveList ml;
        pos_.gen_legal(ml);
        if (ml.n == 0) return -VALUE_MATE + ply;
        if (qd >= 6) { in_qs_ = true; const int v = eval_at(ply); in_qs_ = false; return v; }
        int best = -VALUE_INF, non_rep = 0;
        for (int i = 0; i < ml.n; ++i) {
            MoveDelta md;
            pos_.make(ml.m[i], u, nn_delta(md));
            if (occurrences(pos_.key, ply) >= 3) {
                pos_.unmake(u);
                best = std::max(best, -VALUE_MATE + ply + 1);
                continue;
            }
            ++non_rep;
            nn_push(ply + 1, md);
            keys_[ply + 1] = pos_.key;
            const int s = -qsearch(-beta, -alpha, ply + 1, qd + 1);
            pos_.unmake(u);
            if (KIJIN_STOPPED()) return 0;
            if (s > best) {
                best = s;
                q_best_move = ml.m[i];
                if (s > alpha) {
                    alpha = s;
                    if (s >= beta) break;
                }
            }
        }
        if (non_rep && !q_deeper) eng_->tt_store(pos_.key, q_best_move, best, 0, best >= beta ? 2 : (best > q_orig_alpha ? 3 : 1), ply);
        return non_rep ? best : 0;
    }

    // (no mate1ply here: at every qsearch entry it cost ~30 % NPS in positions with full hands;
    // the main search still runs it on TT misses)

    in_qs_ = true;
    const int stand = eval_at(ply);
    in_qs_ = false;
    if (stand >= beta) return stand;
    if (stand > alpha) alpha = stand;
    if (qd >= 10) return stand;
    int best = stand;

    MoveList ps;
    pos_.gen_pseudo(ps, GEN_BOARD);  // captures only: drops are never captures (P2.1)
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
        MoveDelta md;
        pos_.make(caps[i], u, nn_delta(md));
        if (pos_.in_check(us) || occurrences(pos_.key, ply) >= 3) {
            pos_.unmake(u);
            continue;
        }
        nn_push(ply + 1, md);
        keys_[ply + 1] = pos_.key;
        const int s = -qsearch(-beta, -alpha, ply + 1, qd + 1);
        pos_.unmake(u);
        if (KIJIN_STOPPED()) return 0;
        if (s > best) {
            best = s;
            q_best_move = caps[i];
            if (s > alpha) {
                alpha = s;
                if (s >= beta) break;
            }
        }
    }
    if (!q_deeper) eng_->tt_store(pos_.key, q_best_move, best, 0, best >= beta ? 2 : (best > q_orig_alpha ? 3 : 1), ply);
    return best;
}

int Worker::search(int alpha, int beta, int depth, int ply, bool pv_node) {
    KIJIN_TICK();
    const int us = pos_.stm;
    const bool in_check = pos_.in_check(us);
    if (depth <= 0 && !in_check) return qsearch(alpha, beta, ply, 0);
    if (depth <= 0) depth = 1;
    if (ply >= MAX_PLY) return eval_at(ply);

    if (ply > 0) {
        alpha = std::max(alpha, -VALUE_MATE + ply);
        beta = std::min(beta, VALUE_MATE - ply - 1);
        if (alpha >= beta) return alpha;
    }

    Move tt_move = MOVE_NONE;
    TTData tte;
    const bool tt_hit = eng_->tt_probe(pos_.key, tte);
    if (tt_hit) {
        tt_move = tte.move;
        if (!pv_node && tte.depth >= depth) {
            const int s = score_from_tt(tte.score, ply);
            if (tte.bound == 3 || (tte.bound == 2 && s >= beta) || (tte.bound == 1 && s <= alpha)) return s;
        }
    }

    // internal iterative reduction (P3): no hash move at a deep node -> search it one ply shallower
    if (!in_check && depth >= 5 && tt_move == MOVE_NONE) --depth;

    // mate in one (only on a TT miss: a stored entry means this node was already tried)
    if (ply > 0 && !in_check && !tt_hit) {
        const int s = mate1_score(ply);
        if (s) {
            eng_->tt_store(pos_.key, mate1_move_, s, depth + 6, 3, ply);
            return s;
        }
    }

    const int static_eval = in_check ? -VALUE_INF : eval_at(ply);
    if (!pv_node && !in_check && depth <= 3 && std::abs(beta) < VALUE_MATE_BOUND && static_eval - 140 * depth >= beta)
        return static_eval;

    // mate threat (Gikou style): passing the turn lets the opponent mate -> no move-count / futility
    // pruning and no LMR at this node
    bool threat = false;
    if (!pv_node && !in_check && ply > 0 && depth >= 3 && static_eval >= beta && !pos_.reserve_pending(us) &&
        std::abs(beta) < VALUE_MATE_BOUND) {
        const int R = 2 + depth / 4 + std::min(3, (static_eval - beta) / 200);
        pos_.do_null();
        if (net_) nn_acc_->push_null(ply + 1);
        const int saved_null_ply = null_ply_;
        if (null_ply_ < 0) null_ply_ = ply + 1;
        keys_[ply + 1] = pos_.key;
        cidx_[ply] = -1;
        const int s = -search(-beta, -beta + 1, depth - 1 - R, ply + 1, false);
        pos_.undo_null();
        null_ply_ = saved_null_ply;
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
    int n_tdrops = 0;           // threat drops rescued from pruning at this node (<= THREAT_DROPS_MAX)
    const bool rescue = depth >= 2;  // at depth 1 the threat cannot be realised before qsearch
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
            ((depth <= 5 && move_count >= 3 + depth * depth * 2) || (depth <= 3 && static_eval + 120 + 130 * depth <= alpha)) &&
            !rescue) {
            // every quiet drop would be pruned (and none can be rescued as a threat drop): skip generating them
            for (int t = 0; t < NPT; ++t)
                if (pos_.pris[us][t]) { ++non_rep; break; }  // pruned legal drops exist
            continue;
        }
        pos_.gen_legal(ml, what);
        legal_total += ml.n;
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
            int s = 0;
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
            keyed[i] = (uint64_t(uint32_t(s) + (1u << 30)) << 32) | m;
        }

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
            const int d = mv_dst(m);
            const bool capture = (mv_kind(m) == MK_SINGLE || mv_kind(m) == MK_TEAM) && pos_.h[d] && pc(pos_.top(d)) != us;

            const bool quiet = !capture && m != tt_move && m != killers_[ply][0] && m != killers_[ply][1];
            const bool maybe_check = pos_.may_give_check(m);
            bool tdrop = false;  // threat drop (see threat_drop): rescued from pruning, no extra history reduction
            // late-move and futility pruning of quiet, non-checking moves near the leaves
            if (!pv_node && !in_check && !threat && move_count > 0 && quiet && !maybe_check && std::abs(alpha) < VALUE_MATE_BOUND &&
                best > -VALUE_MATE_BOUND) {  // never prune while every move so far loses (mate scores stay sound)
                const bool lmp = depth <= 5 && move_count >= 3 + depth * depth * 2;
                const bool futile = depth <= 3 && static_eval + 120 + 130 * depth <= alpha;
                if ((lmp || futile) && !(rescue && n_tdrops < THREAT_DROPS_MAX && threat_drop(pos_, m))) {
                    ++non_rep;  // a legal alternative exists (repetition status not needed for pruning)
                    continue;
                }
                if (lmp || futile) { tdrop = true; ++n_tdrops; }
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
            // (classified on the position before the move; only needed when history would add reduction)
            if (!tdrop && quiet && !maybe_check && mv_kind(m) == MK_DROP && depth >= 3 && move_count >= 2 && quiet_stat(m) <= -12000)
                tdrop = threat_drop(pos_, m);

            MoveDelta md;
            pos_.make(m, u, nn_delta(md));
            eng_->tt_prefetch(pos_.key);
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
            nn_push(ply + 1, md);
            keys_[ply + 1] = pos_.key;
            cidx_[ply] = pidx(m);
            const int new_depth = depth - 1 + (gives_check && ply < 2 * depth + 4 ? 1 : 0);
            int s;
            if (move_count == 1) {
                s = -search(-beta, -alpha, new_depth, ply + 1, pv_node);
            } else {
                int r = 0;
                if (depth >= 3 && move_count > 2 && quiet && !in_check && !threat && best > -VALUE_MATE_BOUND) {
                    r = LMR[std::min(depth, 63)][std::min(move_count, 255)];
                    if (pv_node) --r;
                    if (gives_check) --r;
                    const int hr = quiet_stat(m) / 12000;  // history: well-behaved moves are reduced less
                    if (hr > 0 || !tdrop) r -= hr;  // threat drops: never reduced beyond plain LMR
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
    const int bound = best >= beta ? 2 : (best > orig_alpha ? 3 : 1);
    eng_->tt_store(pos_.key, best_move, best, depth, bound, ply);
    return best;
}

void Worker::iterate(int max_depth, bool) {
    // helper thread: plain iterative deepening; odd helpers start one ply deeper for diversity
    int best_score = 0;
    // Lazy SMP depth diversification (Stockfish skip-block pattern): helpers skip different depths
    static constexpr int SKIP_SIZE[20] = {1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4};
    static constexpr int SKIP_PHASE[20] = {0, 1, 0, 1, 2, 3, 0, 1, 2, 3, 4, 5, 0, 1, 2, 3, 4, 5, 6, 7};
    for (int d = 1; d <= max_depth; ++d) {
        if (d >= 3 && ((d + SKIP_PHASE[(id_ - 1) % 20]) / SKIP_SIZE[(id_ - 1) % 20]) % 2) continue;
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

Move Engine::dfpn_probe(const Position& p, uint64_t node_limit, int64_t ms_limit) {
    Worker& w = *workers_[0];
    w.prepare(p);
    return w.dfpn_root(node_limit, ms_limit);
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
    node_limit_ = lim.nodes;
    start_ = std::chrono::steady_clock::now();
    const int us = root.stm;
    int64_t soft = 0;
    // fixed budget (go movetime, or the byoyomi-only phase of a clock): saving time buys nothing, so the
    // search runs until the hard deadline and the iteration in progress is aborted there
    bool fixed_budget = false;
    time_limited_ = false;
    tick_mask_ = 1023;
    if (!lim.infinite) {
        if (lim.movetime > 0) {
            hard_ms_ = std::max<int64_t>(5, lim.movetime - move_overhead_ms);
            soft = hard_ms_;
            fixed_budget = true;
            time_limited_ = true;
            tick_mask_ = hard_ms_ < 400 ? 255 : 1023;
        } else if (lim.time[us] >= 0) {
            const int64_t t = lim.time[us], b = lim.period[us], inc = lim.inc[us];
            if (t > 0) {
                // main time left: spend about t/30 plus the increment and half the byoyomi; the hard
                // limit sits only a little above the soft one (P1: it used to be t/4, far too lax)
                soft = std::max<int64_t>(5, t / 30 + inc + b / 2 - move_overhead_ms);
                hard_ms_ = std::min<int64_t>(t / 4 + inc + b - move_overhead_ms, t + b - move_overhead_ms);
                hard_ms_ = std::min<int64_t>(hard_ms_, soft + std::max<int64_t>(100, soft / 4));
            } else {
                // byoyomi only: the period is free, use nearly all of it
                hard_ms_ = b + inc - move_overhead_ms;
                soft = hard_ms_ * 9 / 10;
                fixed_budget = true;
            }
            hard_ms_ = std::max<int64_t>(5, hard_ms_);
            soft = std::clamp<int64_t>(soft, 5, hard_ms_);
            time_limited_ = true;
            tick_mask_ = hard_ms_ < 400 ? 255 : 1023;  // K-08: look at the clock more often when time is short
        }
    }
    std::memset(game_bloom_, 0, sizeof game_bloom_);
    for (const auto& kv : game_counts) game_bloom_[(kv.first >> 6) & 63] |= 1ULL << (kv.first & 63);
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

    // Root mate proof (df-pn): a short probe before the normal search, a larger one once the search says we
    // are better (see the iteration loop). A forced mate beyond the fixed-depth horizon wins at once.
    auto try_mate = [&](uint64_t nodes, int64_t ms) -> Move {
        const Move mm = main.dfpn_root(nodes, std::max<int64_t>(2, ms));
        if (mm != MOVE_NONE) {
            if (score_out) *score_out = VALUE_MATE - 21;
            if (on_info) {
                const int64_t t = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start_).count();
                on_info(SearchInfo{1, VALUE_MATE - 21, total_nodes(), t, {mm}});
            }
        }
        return mm;
    };
    const bool dfpn_ok = dfpn_pct > 0 && n_root > 1 && !stop && lim.nodes == 0;
    if (dfpn_ok) {
        const Move mm = try_mate(2000, (time_limited_ ? soft : 1000) * dfpn_pct / 400);
        if (mm != MOVE_NONE) return mm;
    }

    std::vector<std::thread> helpers;
    const int max_depth = lim.depth;
    for (size_t i = 1; i < workers_.size(); ++i)
        helpers.emplace_back([this, i, max_depth]() { workers_[i]->iterate(max_depth, false); });

    Move best = main.root_best;
    int best_score = 0;
    // iteration-time bookkeeping for the "can the next iteration finish?" decision (P1)
    int64_t iter_start = 0, prev_iter_ms = 0;
    Move prev_best = MOVE_NONE;
    int stable = 0, prev_score = 0;
    for (int d = 1; d <= max_depth; ++d) {
        iter_start = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start_).count();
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
        if (dfpn_ok && d == 6 && s >= 50) {  // better and still unresolved: a deeper mate proof
            const Move mm = try_mate(60000, (time_limited_ ? soft : 1000) * dfpn_pct / 100);
            if (mm != MOVE_NONE) {
                stop = true;
                for (auto& th : helpers) th.join();
                return mm;
            }
        }
        if (n_root == 1 && time_limited_) break;
        if (time_limited_ && !fixed_budget) {
            // stability (main-clock phase only): a new best move or a falling score earns more time, a
            // settled search less
            if (best != prev_best || d == 1) stable = 0; else ++stable;
            double scale = 1.0;
            if (d > 1 && best != prev_best) scale = 1.35;
            if (d >= 6 && s + 30 < prev_score) scale += 0.15;
            if (scale == 1.0 && stable >= 5) scale = 0.8;
            prev_best = best;
            prev_score = s;
            // estimate the next iteration from the growth of the last one (clamped), and start it
            // only if most of it fits: a partly searched iteration still returns a sound move
            const int64_t it_ms = std::max<int64_t>(1, ms - iter_start);
            double growth = prev_iter_ms > 0 ? double(it_ms) / double(prev_iter_ms) : 3.0;
            growth = std::clamp(growth, 1.5, 4.0);
            prev_iter_ms = it_ms;
            const double soft_eff = std::min(double(soft) * scale, double(hard_ms_) * 0.9);
            if (double(ms) + double(it_ms) * growth * 0.6 > soft_eff) break;
        }
        if (std::abs(s) >= VALUE_MATE_BOUND && d > (VALUE_MATE - std::abs(s)) + 2) break;
        if (node_limit_ && total_nodes() >= node_limit_) break;
    }
    stop = true;
    for (auto& t : helpers) t.join();
    // a helper that completed a deeper iteration with a better score overrides the main thread; a proven
    // win (mate score from a completed iteration) shorter than the current one overrides at any depth,
    // since helpers skip depths and often finish the same depth as the main thread
    for (size_t i = 1; i < workers_.size(); ++i) {
        const Worker& w = *workers_[i];
        if (w.completed_move == MOVE_NONE || w.completed_depth == 0 || w.completed_score <= best_score) continue;
        if (w.completed_depth > main.completed_depth || w.completed_score >= VALUE_MATE_BOUND) {
            best = w.completed_move;
            best_score = w.completed_score;
        }
    }
    if (score_out) *score_out = best_score;
    return best;
}

}  // namespace kijin
