// Kijin - Co Long Phuong engine. GPL-3.0.
#pragma once
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <immintrin.h>
#include <functional>
#include <memory>
#include <unordered_map>
#include <vector>

#include "core.h"
#include "nnue.h"

namespace kijin {

constexpr const char* KIJIN_VERSION = "v1-9";  // handshake name; bump with every release

constexpr int VALUE_MATE = 30000;
constexpr int VALUE_INF = 32000;
constexpr int VALUE_MATE_BOUND = VALUE_MATE - 1000;
constexpr int MAX_PLY = 128;

int evaluate(const Position& pos);  // HCE, side-to-move relative (the search uses NNUE instead when a net is active)
int piece_value(int t);
constexpr int EVAL_NW = 122;
extern int EVW[EVAL_NW];                          // HCE weights (eval.cpp)
void eval_features(const Position& pos, int* f);  // evaluate(pos) == sum EVW[i] * f[i]

// Incremental evaluation state (P6). The material / rank / facing / hand features of the HCE are sums over
// stacks, so a move only changes the touched squares and the hands; the king-zone / mobility features are
// recomputed from the position. value() equals evaluate(). This is the interface a NNUE accumulator plugs
// into: refresh(root), push(delta, position after the move) after Position::make(m, u, &delta), pop() after
// unmake.
class EvalAcc {
public:
    EvalAcc();
    void refresh(const Position& p);
    void push(const MoveDelta& d, const Position& after);
    void pop();
    int value(const Position& p) const;
    void features(const Position& p, int* f) const;  // full stm-relative vector, == eval_features
    const int* local() const { return st_[top_].data(); }  // absolute (CAM - XANH) local features
private:
    std::vector<std::array<int, EVAL_NW>> st_;
    int top_ = 0;
};

// Debug: when `on`, every Worker::eval_at() during a real search cross-checks the incremental NNUE value with
// a full refresh of the current position, the accumulators with refresh_acc(), the side to move with the ply
// parity from the root (null moves included) and the incremental key (dev command nnuesearchcheck).
struct NnueSearchCheck {
    std::atomic<bool> on{false};
    std::atomic<uint64_t> evals{0}, helper_evals{0}, qs_evals{0}, after_null{0};
    std::atomic<uint64_t> eval_mismatch{0}, acc_mismatch{0}, stm_mismatch{0}, key_mismatch{0}, net_mismatch{0}, clamp_hits{0};
    std::atomic<uint64_t> final_mismatch{0}, residual_evals{0};
    void reset() {
        for (auto* a : {&evals, &helper_evals, &qs_evals, &after_null, &eval_mismatch, &acc_mismatch, &stm_mismatch, &key_mismatch,
                        &net_mismatch, &clamp_hits, &final_mismatch, &residual_evals})
            a->store(0);
    }
};
extern NnueSearchCheck g_nncheck;

struct Limits {
    int64_t movetime = -1;
    int64_t time[2] = {-1, -1};
    int64_t inc[2] = {0, 0};
    int64_t period[2] = {0, 0};
    bool infinite = false;
    int depth = MAX_PLY - 8;
    uint64_t nodes = 0;
};

// Lockless TT entry: key is stored xor-ed with the data word, so torn writes are detected.
struct TTEntry {
    std::atomic<uint64_t> keyx{0};
    std::atomic<uint64_t> data{0};
};
struct TTData {
    Move move;
    int score;
    int depth;
    int bound;  // 1 upper, 2 lower, 3 exact
};

struct SearchInfo {
    int depth;
    int score;
    uint64_t nodes;
    int64_t ms;
    std::vector<Move> pv;
};

class Engine;

class Worker {
public:
    Worker(Engine* e, int id);
    void prepare(const Position& root);
    int search(int alpha, int beta, int depth, int ply, bool pv_node);
    int qsearch(int alpha, int beta, int ply, int qd);
    Move root_best = MOVE_NONE;
    std::atomic<uint64_t> nodes{0};
    int completed_depth = 0;
    int completed_score = 0;
    Move completed_move = MOVE_NONE;
    void iterate(int max_depth, bool main);  // helper threads
    // Proof-number (df-pn) mate solver over checking moves: returns the first move of a proven forced
    // mate from the root position, or MOVE_NONE (no proof within the node / time budget).
    Move dfpn_root(uint64_t node_limit, int64_t ms_limit);

private:
    int occurrences(uint64_t key, int ply) const;
    int mate1_score(int ply);  // VALUE_MATE - (ply + 1) if a non-repeating mate in one exists, else 0
    // Static exchange evaluation of a capture (stack values; exact make/unmake, least valuable
    // attacker first, revealed stack pieces and legality handled by the real board).
    int see(Move m);
    int see_rec(int d, int n);
    void clear_tables();
    // Static evaluation of pos_ at `ply`: NNUE (lazy accumulator stack) when a network is active, else HCE.
    int eval_at(int ply);
    void nn_debug_check(int ply, int v, int fin);  // g_nncheck (debug only)
    int root_stm_ = 0;
    bool in_qs_ = false;     // debug bookkeeping: eval_at called from qsearch
    int null_ply_ = -1;      // debug bookkeeping: deepest ply reached through a null move (-1 none)
    // After pos_.make(m, u, &md) for a move searched at ply + 1: record the NNUE feature difference.
    void nn_push(int child_ply, const MoveDelta& md) {
        if (net_) nn_acc_->push(child_ply, md, pos_);
    }
    MoveDelta* nn_delta(MoveDelta& md) { return net_ ? &md : nullptr; }
    const nnue::Network* net_ = nullptr;  // network of the current search (nullptr = HCE)
    std::unique_ptr<nnue::AccStack> nn_acc_;
    Move mate1_move_ = MOVE_NONE;
    // df-pn state (dfpn.cpp)
    struct DfpnEntry { uint32_t pn = 1, dn = 1; };
    std::unordered_map<uint64_t, DfpnEntry> dfpn_tt_;
    uint64_t dfpn_nodes_ = 0, dfpn_limit_ = 0;
    int64_t dfpn_ms_ = 0;
    std::chrono::steady_clock::time_point dfpn_start_;
    bool dfpn_abort_ = false;
    void dfpn_children(bool or_node, int ply, MoveList& out);
    void dfpn_mid(bool or_node, uint32_t thpn, uint32_t thdn, int ply);
    Engine* eng_;
    int id_;
    Position pos_;
    uint64_t keys_[MAX_PLY + 8];
    Move killers_[MAX_PLY + 8][2];
    int32_t history_[2][NSQ + NPT][NSQ];  // butterfly, gravity-bounded to +-HIST_MAX
    // continuation history: [prev piece index][current piece index], piece index =
    // (color * NPT + ptype) * NSQ + dst; prev = move at ply-1 / ply-2 (-1 after a null move)
    static constexpr int PIDX = 2 * NPT * NSQ;
    std::unique_ptr<int16_t[]> cont_;
    int16_t caphist_[PIDX][NPT];  // [mover piece index][captured top type]
    int cidx_[MAX_PLY + 8];
    friend class Engine;
};

class Engine {
public:
    Engine();
    ~Engine();
    void set_hash_mb(int mb);
    void clear_hash();
    void set_threads(int n);
    int64_t move_overhead_ms = 15;
    int dfpn_pct = 0;  // (experiment, 0 = off: gate v1-9a vs v1-8 = 60-59-2) share (%) of the soft time spent on a root mate proof before the normal search; 0 = off

    // Root position and full game repetition counts (key -> occurrences, root included).
    Position root;
    std::unordered_map<uint64_t, int> game_counts;

    std::atomic<bool> stop{false};
    // Clears `stop`; call before each think(). think() itself never clears it, so a stop request
    // that arrives before the search thread starts is not lost (F-01).
    void new_search() { stop = false; }
    Move think(const Limits& lim, const std::function<void(const SearchInfo&)>& on_info, int* score_out = nullptr);

    // shared state used by workers
    bool tt_probe(uint64_t key, TTData& out) const;
    void tt_prefetch(uint64_t key) const { _mm_prefetch(reinterpret_cast<const char*>(&tt_[key & tt_mask_]), _MM_HINT_T0); }
    void tt_store(uint64_t key, Move m, int score, int depth, int bound, int ply);
    void check_time();
    uint64_t total_nodes() const;

    // Root moves allowed for the search (sorted by move) with their -qsearch score; empty = no
    // restriction. Moves that let the opponent mate at once are removed when an alternative exists.
    std::vector<std::pair<Move, int>> root_moves;
    bool root_lookup(Move m, int& score) const;
    // Dev / test: df-pn mate proof for `p` (side to move not in check or in check), MOVE_NONE if none found.
    Move dfpn_probe(const Position& p, uint64_t node_limit, int64_t ms_limit);

private:
    std::vector<Move> extract_pv(Move first);
    std::unique_ptr<TTEntry[]> tt_;
    uint64_t tt_mask_ = 0;
    std::vector<std::unique_ptr<Worker>> workers_;
    uint64_t node_limit_ = 0;
    std::chrono::steady_clock::time_point start_;
    int64_t hard_ms_ = 0;
    uint64_t game_bloom_[64] = {};  // 4096-bit filter over game_counts keys (built in think)
    uint32_t tick_mask_ = 1023;  // the main worker checks the clock every tick_mask_+1 nodes
    bool time_limited_ = false;
    friend class Worker;
};

}  // namespace kijin
