// Kijin - Co Long Phuong engine. GPL-3.0.
// NNUE v1 (reports/nnue_v1_spec.md): 6736 features per perspective -> FT 256 (x2) -> 32 -> 32 -> 1,
// Stockfish halfkp_256x2-32-32 style quantisation. The spec is a contract shared with the Python
// trainer: feature indices, quantisation and file layout must not change on one side only.
#pragma once
#include <cstdint>
#include <memory>
#include <string>

#include "core.h"

namespace kijin::nnue {

constexpr int N_FEATURES = 6736;
constexpr int FT_OUT = 256;
constexpr int L1_IN = 2 * FT_OUT;
constexpr int L1_OUT = 32;
constexpr int L2_OUT = 32;
constexpr int HAND_CAP = 18;     // hand features k = 1..min(n, 18)
constexpr int MAX_ACTIVE = 64;   // <= 40 board pieces + hand features (<= pieces in hand) + 4 reserve flags
constexpr int OUT_SCALE = 600;   // eval_cp = raw * 600 / (127 * 64)

// Feature indices (spec section 2) for perspective `persp` (absolute colour CAM / XANH).
inline int sq_rel(int persp, int s) { return persp == XANH ? 80 - s : s; }
inline int idx_top(int persp, Piece q, int s) {
    const int rc = pc(q) != persp, f = persp == XANH ? (pf(q) + 2) & 3 : pf(q);
    return ((rc * 8 + pt(q)) * 4 + f) * 81 + sq_rel(persp, s);
}
inline int idx_below(int persp, Piece q, int s) { return 5184 + ((pc(q) != persp) * 8 + pt(q)) * 81 + sq_rel(persp, s); }
inline int idx_hand(int persp, int c, int t, int k) { return 6480 + ((c != persp) * 7 + (t - 1)) * 18 + (k - 1); }  // t 1..7, k 1..18
inline int idx_res(int persp, int c, int i) { return 6732 + (c != persp) * 2 + i; }

// Active features of `p` from perspective `persp`; returns the count (<= MAX_ACTIVE).
int features(const Position& p, int persp, uint16_t* out);

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4324)  // padding due to alignas is intended (aligned SIMD rows)
#endif
struct alignas(64) Network {
    int16_t ft_bias[FT_OUT];
    int16_t ft_w[N_FEATURES * FT_OUT];  // row per feature
    int32_t l1_bias[L1_OUT];
    int8_t l1_w[L1_OUT * L1_IN];        // row per output neuron; columns 0..255 = us, 256..511 = them
    int32_t l2_bias[L2_OUT];
    int8_t l2_w[L2_OUT * L1_OUT];
    int32_t out_bias;
    int8_t out_w[L2_OUT];
    // false: KJNNUE1, eval = nnue_cp. true: KJNNUE2 residual net (spec 8b), eval = HCE evaluate() + nnue_cp.
    bool residual = false;
};

bool load_file(const std::string& path, Network& net, std::string* err);
bool save_file(const std::string& path, const Network& net);
void randomize(Network& net, uint64_t seed);  // small random weights (tests only); keeps net.residual

// Accumulator of one perspective from scratch: bias + sum of active rows.
void refresh_acc(const Network& net, const Position& p, int persp, int16_t* acc);
// Forward pass from the two accumulators (us = side to move). Returns eval_cp (side to move), unclamped.
int forward(const Network& net, const int16_t* us, const int16_t* them, bool scalar = false);
// Full evaluation from scratch (refresh both perspectives + forward), side to move.
int evaluate_full(const Network& net, const Position& p, bool scalar = false);
// Final static evaluation (side to move), clamped to +-(VALUE_MATE_BOUND - 1): nnue_cp, plus the HCE
// evaluate(p) for a residual (KJNNUE2) net. `nn_cp` is the network output for p.
int final_eval(const Network& net, const Position& p, int nn_cp);
// Field-by-field equality (tests).
bool same(const Network& a, const Network& b);

// ---- global network state (engine options EvalFile / UseNNUE)
// load(): replaces the current network; on failure no network is loaded (HCE is used).
// Must not be called while a search runs (the protocol stops and joins the search first).
bool load(const std::string& path, std::string* err = nullptr);
void install(std::unique_ptr<Network> net, const std::string& name);  // tests: a generated network
void set_use(bool on);
bool use();
const Network* loaded();
const Network* active();           // loaded() if UseNNUE, else nullptr
const std::string& loaded_name();  // path of the loaded network ("" if none)
std::string default_path();        // kijin.nn next to the executable
void load_default_once();          // loads default_path() once (silently ignored when absent / invalid)

// ---- per-search-thread accumulator stack, one slot per ply, lazily updated.
// push(ply, delta, after) after Position::make(m, u, &delta) records the feature difference; the
// accumulator itself is only computed when an evaluation at that ply (or below) needs it.
class AccStack {
public:
    AccStack();
    void refresh(int ply, const Network& net, const Position& p);
    void push(int ply, const MoveDelta& d, const Position& after);
    void push_null(int ply);  // the null move changes no feature: same accumulators, other side to move
    int evaluate(int ply, const Network& net, const Position& p, bool scalar = false);
    const int16_t* acc(int ply, const Network& net, int persp);  // computed accumulator (tests)

private:
    struct alignas(64) Slot {
        int16_t acc[2][FT_OUT];
        bool computed = false;
        uint8_t n_add = 0, n_rem = 0;
        uint16_t add[2][MAX_ACTIVE];
        uint16_t rem[2][MAX_ACTIVE];
    };
    void ensure(int ply, const Network& net);
    std::unique_ptr<Slot[]> s_;
};
#ifdef _MSC_VER
#pragma warning(pop)
#endif

}  // namespace kijin::nnue
