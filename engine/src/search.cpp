// Kijin - Co Long Phuong engine. GPL-3.0.
// Search v0: iterative deepening PVS with TT, qsearch (captures), NMP, LMR, killers/history.
// Repetition: a move creating the 3rd occurrence loses for the mover; if every legal move
// does so the node is a draw (Dieu 5, Thien Nhat Hoa) - same as the GUI referee.
#include "search.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace kijin {

namespace {

constexpr int PV_VALUE[NPT] = {0, 520, 480, 400, 380, 950, 850, 100};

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

int stack_value(const Position& p, int s) {
    int v = 0;
    for (int l = 0; l < p.h[s]; ++l) v += PV_VALUE[pt(p.stk[s][l])];
    return v;
}

}  // namespace

int piece_value(int t) { return PV_VALUE[t]; }

int evaluate(const Position& pos) {
    int mat[2] = {0, 0}, mob[2] = {0, 0}, kattack[2] = {0, 0};
    BB kzone[2];
    for (int c = 0; c < 2; ++c) {
        int k = pos.ksq[c];
        if (k < 0) continue;
        int kr = k / 9, kc = k % 9;
        for (int dr = -1; dr <= 1; ++dr)
            for (int dc = -1; dc <= 1; ++dc) {
                int r = kr + dr, cc = kc + dc;
                if (r >= 0 && r < 9 && cc >= 0 && cc < 9) kzone[c].set(r * 9 + cc);
            }
    }
    for (int s = 0; s < NSQ; ++s) {
        if (!pos.h[s]) continue;
        const Piece tp = pos.top(s);
        const int c = pc(tp);
        for (int l = 0; l < pos.h[s]; ++l) mat[c] += PV_VALUE[pt(pos.stk[s][l])] * (l == pos.h[s] - 1 ? 100 : 92) / 100;
        BB t = pos.targets(s);
        mob[c] += (t & ~pos.occ[c]).popcount();
        kattack[other(c)] += (t & kzone[other(c)]).popcount();
    }
    int hand[2] = {0, 0};
    for (int c = 0; c < 2; ++c) {
        for (int t = 0; t < NPT; ++t) hand[c] += pos.pris[c][t] * PV_VALUE[t] * 112 / 100;
        hand[c] += pos.res[c][0] * PV_VALUE[LONG] + pos.res[c][1] * PV_VALUE[PHUONG];
    }
    int sc[2];
    for (int c = 0; c < 2; ++c) {
        // king danger grows with attacks into the king zone and with the opponent's hand
        int danger = kattack[c] * 14 + kattack[c] * hand[other(c)] / 400;
        sc[c] = mat[c] + hand[c] + 3 * mob[c] - danger;
    }
    const int us = pos.stm;
    return sc[us] - sc[other(us)] + 12;
}

// ---------------------------------------------------------------- engine

Engine::Engine() {
    set_hash_mb(64);
    std::memset(history_, 0, sizeof history_);
    std::memset(killers_, 0, sizeof killers_);
}

void Engine::set_hash_mb(int mb) {
    size_t n = 1;
    size_t want = size_t(std::max(1, mb)) * 1024 * 1024 / sizeof(TTEntry);
    while (n * 2 <= want) n *= 2;
    tt_.assign(n, TTEntry{});
    tt_mask_ = n - 1;
}

void Engine::clear_hash() {
    std::fill(tt_.begin(), tt_.end(), TTEntry{});
    std::memset(history_, 0, sizeof history_);
}

TTEntry* Engine::tt_probe(uint64_t key) {
    TTEntry& e = tt_[key & tt_mask_];
    return e.key == key && e.bound ? &e : nullptr;
}

void Engine::tt_store(uint64_t key, Move m, int score, int depth, int bound, int ply) {
    TTEntry& e = tt_[key & tt_mask_];
    if (e.key == key && e.depth > depth + 2 && bound != 3) return;
    if (m == MOVE_NONE && e.key == key) m = e.move;
    e.key = key;
    e.move = m;
    e.score = int16_t(score_to_tt(score, ply));
    e.depth = uint8_t(std::clamp(depth, 0, 255));
    e.bound = uint8_t(bound);
}

int Engine::occurrences(uint64_t key, int ply) const {
    // occurrences of `key` if it is reached at ply+1: game history + current search path + itself
    int n = 1;
    auto it = game_counts.find(key);
    if (it != game_counts.end()) n += it->second;
    for (int i = 1; i <= ply; ++i)
        if (keys_[i] == key) ++n;
    return n;
}

void Engine::check_time() {
    if (node_limit_ && nodes_ >= node_limit_) stop = true;
    if (!time_limited_) return;
    int64_t ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start_).count();
    if (ms >= hard_ms_) stop = true;
}

int Engine::qsearch(int alpha, int beta, int ply, int qd) {
    if ((++nodes_ & 1023) == 0) check_time();
    if (stop.load(std::memory_order_relaxed)) return 0;
    if (ply >= MAX_PLY) return evaluate(pos_);
    const int us = pos_.stm;
    const bool in_check = pos_.in_check(us);
    Undo u;

    if (in_check) {
        MoveList ml;
        pos_.gen_legal(ml);
        if (ml.n == 0) return -VALUE_MATE + ply;
        if (qd >= 6) return evaluate(pos_);
        int best = -VALUE_INF;
        int non_rep = 0;
        for (int i = 0; i < ml.n; ++i) {
            pos_.make(ml.m[i], u);
            if (occurrences(pos_.key, ply) >= 3) {
                pos_.unmake(u);
                best = std::max(best, -VALUE_MATE + ply + 1);
                continue;
            }
            ++non_rep;
            keys_[ply + 1] = pos_.key;
            int s = -qsearch(-beta, -alpha, ply + 1, qd + 1);
            pos_.unmake(u);
            if (stop) return 0;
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

    int stand = evaluate(pos_);
    if (stand >= beta) return stand;
    if (stand > alpha) alpha = stand;
    if (qd >= 10) return stand;
    int best = stand;

    MoveList ps;
    pos_.gen_pseudo(ps);
    Move caps[512];
    int val[512], n = 0;
    for (int i = 0; i < ps.n && n < 512; ++i) {
        Move m = ps.m[i];
        int k = mv_kind(m);
        if ((k != MK_SINGLE && k != MK_TEAM) || mv_rot(m) != 0) continue;
        int d = mv_dst(m);
        if (!pos_.h[d] || pc(pos_.top(d)) == us) continue;
        int cv = stack_value(pos_, d);
        if (stand + cv + 200 <= alpha) continue;  // delta pruning
        caps[n] = m;
        val[n++] = cv * 16 - PV_VALUE[mv_ptype(m)];
    }
    for (int i = 0; i < n; ++i) {
        int bi = i;
        for (int j = i + 1; j < n; ++j)
            if (val[j] > val[bi]) bi = j;
        std::swap(caps[i], caps[bi]);
        std::swap(val[i], val[bi]);
        pos_.make(caps[i], u);
        if (pos_.in_check(us) || occurrences(pos_.key, ply) >= 3) {
            pos_.unmake(u);
            continue;
        }
        keys_[ply + 1] = pos_.key;
        int s = -qsearch(-beta, -alpha, ply + 1, qd + 1);
        pos_.unmake(u);
        if (stop) return 0;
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

int Engine::search(int alpha, int beta, int depth, int ply, bool pv_node) {
    if ((++nodes_ & 1023) == 0) check_time();
    if (stop.load(std::memory_order_relaxed)) return 0;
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

    Move tt_move = MOVE_NONE;
    if (TTEntry* e = tt_probe(pos_.key)) {
        tt_move = e->move;
        if (!pv_node && e->depth >= depth) {
            int s = score_from_tt(e->score, ply);
            if (e->bound == 3 || (e->bound == 2 && s >= beta) || (e->bound == 1 && s <= alpha)) return s;
        }
    }

    const int static_eval = in_check ? -VALUE_INF : evaluate(pos_);
    if (!pv_node && !in_check && depth <= 3 && std::abs(beta) < VALUE_MATE_BOUND && static_eval - 140 * depth >= beta)
        return static_eval;

    if (!pv_node && !in_check && ply > 0 && depth >= 3 && static_eval >= beta && !pos_.reserve_pending(us) &&
        std::abs(beta) < VALUE_MATE_BOUND) {
        const int R = 2 + depth / 4;
        pos_.do_null();
        keys_[ply + 1] = pos_.key;
        int s = -search(-beta, -beta + 1, depth - 1 - R, ply + 1, false);
        pos_.undo_null();
        if (stop) return 0;
        if (s >= beta) return s >= VALUE_MATE_BOUND ? beta : s;
    }

    MoveList ml;
    pos_.gen_legal(ml);
    if (ml.n == 0) return -VALUE_MATE + ply;  // checkmate or PAT: side to move loses

    static thread_local int sc[4096];
    for (int i = 0; i < ml.n; ++i) {
        Move m = ml.m[i];
        int s;
        if (m == tt_move) s = 1 << 30;
        else {
            int k = mv_kind(m), d = mv_dst(m);
            if ((k == MK_SINGLE || k == MK_TEAM) && pos_.h[d] && pc(pos_.top(d)) != us)
                s = (1 << 28) + stack_value(pos_, d) * 16 - PV_VALUE[mv_ptype(m)];
            else if (m == killers_[ply][0]) s = (1 << 27) + 2;
            else if (m == killers_[ply][1]) s = (1 << 27) + 1;
            else if (k == MK_DROP) s = history_[us][NSQ + mv_ptype(m)][d];
            else s = history_[us][mv_src(m)][d] - (mv_rot(m) ? 8 : 0);
        }
        sc[i] = s;
    }

    const int orig_alpha = alpha;
    int best = -VALUE_INF, move_count = 0, non_rep = 0;
    Move best_move = MOVE_NONE;
    Undo u;
    for (int i = 0; i < ml.n; ++i) {
        int bi = i;
        for (int j = i + 1; j < ml.n; ++j)
            if (sc[j] > sc[bi]) bi = j;
        std::swap(ml.m[i], ml.m[bi]);
        std::swap(sc[i], sc[bi]);
        const Move m = ml.m[i];
        const int d = mv_dst(m);
        const bool capture = (mv_kind(m) == MK_SINGLE || mv_kind(m) == MK_TEAM) && pos_.h[d] && pc(pos_.top(d)) != us;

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
        ++non_rep;
        ++move_count;
        keys_[ply + 1] = pos_.key;
        const int new_depth = depth - 1;
        int s;
        if (move_count == 1) {
            s = -search(-beta, -alpha, new_depth, ply + 1, pv_node);
        } else {
            int r = 0;
            if (depth >= 3 && move_count > 3 && !capture && !in_check) {
                r = 1 + (move_count > 12) + (depth > 8);
                if (pv_node) --r;
                r = std::clamp(r, 0, new_depth - 1);
            }
            s = -search(-alpha - 1, -alpha, new_depth - r, ply + 1, false);
            if (s > alpha && r > 0) s = -search(-alpha - 1, -alpha, new_depth, ply + 1, false);
            if (s > alpha && s < beta && pv_node) s = -search(-beta, -alpha, new_depth, ply + 1, true);
        }
        pos_.unmake(u);
        if (stop) return 0;

        if (s > best) {
            best = s;
            best_move = m;
            if (s > alpha) {
                alpha = s;
                if (ply == 0) root_best_ = m;
                if (s >= beta) {
                    if (!capture) {
                        if (killers_[ply][0] != m) {
                            killers_[ply][1] = killers_[ply][0];
                            killers_[ply][0] = m;
                        }
                        int from = mv_kind(m) == MK_DROP ? NSQ + mv_ptype(m) : mv_src(m);
                        int& hv = history_[us][from][d];
                        hv = std::min(hv + depth * depth, 1 << 20);
                    }
                    break;
                }
            }
        }
    }
    if (non_rep == 0) {
        best = 0;  // Thien Nhat Hoa: every legal move repeats a 3rd time
        if (ply == 0) root_best_ = best_move;
    }
    const int bound = best >= beta ? 2 : (best > orig_alpha ? 3 : 1);
    tt_store(pos_.key, best_move, best, depth, bound, ply);
    return best;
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
        TTEntry* e = tt_probe(p.key);
        m = e ? e->move : MOVE_NONE;
    }
    return pv;
}

Move Engine::think(const Limits& lim, const std::function<void(const SearchInfo&)>& on_info, int* score_out) {
    pos_ = root;
    stop = false;
    nodes_ = 0;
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
    keys_[0] = root.key;
    std::memset(killers_, 0, sizeof killers_);
    for (auto& a : history_)
        for (auto& b : a)
            for (auto& v : b) v /= 4;

    MoveList ml;
    pos_.gen_legal(ml);
    if (ml.n == 0) return MOVE_NONE;
    root_best_ = ml.m[0];
    Move best = root_best_;
    int best_score = 0;
    for (int d = 1; d <= lim.depth; ++d) {
        int s;
        if (d >= 5 && std::abs(best_score) < VALUE_MATE_BOUND) {
            int delta = 60;
            int a = best_score - delta, b = best_score + delta;
            while (true) {
                s = search(a, b, d, 0, true);
                if (stop) break;
                if (s <= a) a = std::max(-VALUE_INF, a - delta * 3);
                else if (s >= b) b = std::min(VALUE_INF, b + delta * 3);
                else break;
                delta *= 3;
            }
        } else {
            s = search(-VALUE_INF, VALUE_INF, d, 0, true);
        }
        if (stop) {
            best = root_best_;  // best move of the partial iteration (searched with a full window bound)
            break;
        }
        best = root_best_;
        best_score = s;
        int64_t ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start_).count();
        if (on_info) on_info(SearchInfo{d, s, nodes_, ms, extract_pv(best)});
        if (ml.n == 1 && time_limited_) break;
        if (time_limited_ && ms * 2 > soft) break;
        if (std::abs(s) >= VALUE_MATE_BOUND && d > (VALUE_MATE - std::abs(s)) + 2) break;
        if (node_limit_ && nodes_ >= node_limit_) break;
    }
    if (score_out) *score_out = best_score;
    return best;
}

}  // namespace kijin
