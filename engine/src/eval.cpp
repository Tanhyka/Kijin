// Kijin - Co Long Phuong engine. GPL-3.0.
// Hand-crafted evaluation, linear in its weights (tunable by Texel / elmo loss, tools/tune_hce.py):
// material (top of stack, under the top, hand, reserve), mobility, king-zone danger.
#include "search.h"

#include <algorithm>

namespace kijin {


// Weight layout (see eval_features): [0..7) top material T..B, [7..14) under-top material,
// [14..21) hand, [21..23) reserve LONG/PHUONG, 23 mobility, 24..30 danger terms, 30 tempo.
// Tuned 2026-11-30 (tools/tune_hce.py on gen0 + gen1, 101 features, K = 1260, lambda 0.33, l2 1e-6;
// reports/tune_hce_20261130_1143.json).
int EVW[EVAL_NW] = {
    // top of stack (types TUONG..BINH)
    401, 314, 230, 184, 524, 410, 111,
    // under the top
    361, 246, 160, 108, 282, 154, 93,
    // hand
    373, 234, 380, 250, 463, 385, 82,
    // reserve LONG, PHUONG
    950, 850,
    // mobility
    14,
    // danger: king-zone attacks, attacked zone squares, hand*drop holes, hand*attacked squares,
    // few escapes, few escapes * hand count
    -80, -78, -22, -6, -19, -14,
    // tempo
    156,
    // [31..94) top-piece relative rank tables, types TUONG..BINH x 9 ranks (0 = own back rank)
    37, 39, -2, -30, -35, -3, -12, -6, 13,
    15, 18, -14, 6, -19, 8, 3, -7, -9,
    -30, -33, -10, -11, 39, -6, 47, 2, 1,
    -8, 21, -20, 20, -10, -28, -7, -4, 36,
    8, -28, 12, 30, -14, -7, -8, -6, 14,
    -23, -3, 17, 11, 3, 8, -4, -8, 0,
    14, -17, 15, -25, -7, -18, -1, 5, 34,
    // [94..99) rotatable top piece facing the opponent (initial facing), TUONG SI KI XA BINH
    34, 7, -18, -18, -12,
    // 99 own pieces (tops) in own king zone, 100 distinct piece types in hand
    51, 64,
};

// Material swing of capturing a piece (SEE, capture ordering, delta pruning): the tuned value of the
// piece on the board plus the tuned value of holding it in hand afterwards (P4, K-11: one scale for
// eval and search; it used to be a separate hand-written table).
namespace {
struct PieceSwing {
    int v[NPT];
    PieceSwing() {
        v[VUONG] = 0;
        for (int t = 1; t < NPT; ++t) v[t] = EVW[t - 1] + EVW[14 + t - 1];
    }
} const SWING;
}  // namespace

int piece_value(int t) { return SWING.v[t]; }

int stack_value(const Position& p, int s) {
    int v = 0;
    for (int l = 0; l < p.h[s]; ++l) v += SWING.v[pt(p.stk[s][l])];
    return v;
}

// Feature vector, side-to-move relative (us - them): evaluate(pos) == sum EVW[i] * f[i].
void eval_features(const Position& pos, int* f) {
    std::fill(f, f + EVAL_NW, 0);
    const int us = pos.stm;
    auto sgn = [us](int c) { return c == us ? 1 : -1; };
    int mob[2] = {0, 0}, kattack[2] = {0, 0};
    BB kzone[2], att[2];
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
        for (int l = 0; l < pos.h[s]; ++l) {
            const int t = pt(pos.stk[s][l]);
            if (t == VUONG) continue;
            f[(l == pos.h[s] - 1 ? 0 : 7) + t - 1] += sgn(c);
        }
        const int tt = pt(tp);
        if (tt != VUONG) {
            const int r = s / 9, rel = c == CAM ? r : 8 - r;
            f[31 + (tt - 1) * 9 + rel] += sgn(c);
            static constexpr int ROT_IDX[NPT] = {-1, 0, 1, 2, 3, -1, -1, 4};
            if (ROT_IDX[tt] >= 0 && pf(tp) == init_facing(c)) f[94 + ROT_IDX[tt]] += sgn(c);
        }
        if (kzone[c].test(s)) f[99] += sgn(c);
        BB t = pos.targets(s);
        att[c] |= t;
        mob[c] += (t & ~pos.occ[c]).popcount();
        kattack[other(c)] += (t & kzone[other(c)]).popcount();
    }
    int hand_n[2] = {0, 0};
    for (int c = 0; c < 2; ++c) {
        for (int t = 1; t < NPT; ++t) {
            f[14 + t - 1] += sgn(c) * pos.pris[c][t];
            hand_n[c] += pos.pris[c][t];
            if (pos.pris[c][t]) f[100] += sgn(c);
        }
        f[21] += sgn(c) * pos.res[c][0];
        f[22] += sgn(c) * pos.res[c][1];
    }
    f[23] = mob[us] - mob[other(us)];
    const BB empty = ~(pos.occ[0] | pos.occ[1]);
    for (int c = 0; c < 2; ++c) {
        // King danger of c: attacks into the zone, attacked zone squares, empty zone squares the
        // opponent can drop into (drops make mates frequent), weighted by the opponent's hand.
        const int e = other(c);
        const int att_sq = (att[e] & kzone[c]).popcount();
        const int drop_holes = (empty & kzone[c]).popcount();
        const int escapes = (kzone[c] & ~att[e] & ~pos.occ[c]).popcount();
        const int hn = std::min(hand_n[e], 6);
        const int sg = sgn(c);
        f[24] += sg * kattack[c];
        f[25] += sg * att_sq;
        f[26] += sg * hn * drop_holes;
        f[27] += sg * hn * att_sq;
        if (escapes <= 1) {
            f[28] += sg;
            f[29] += sg * hand_n[e];
        }
    }
    f[30] = 1;
}

int evaluate(const Position& pos) {
    int f[EVAL_NW];
    eval_features(pos, f);
    int v = 0;
    for (int i = 0; i < EVAL_NW; ++i) v += EVW[i] * f[i];
    // K-10: a static score must never look like a mate score (pruning tests use VALUE_MATE_BOUND)
    return std::clamp(v, -(VALUE_MATE_BOUND - 1), VALUE_MATE_BOUND - 1);
}

}  // namespace kijin

// ---------------------------------------------------------------- incremental evaluation (P6)

namespace kijin {

namespace {

constexpr int ROT_IDX_INC[NPT] = {-1, 0, 1, 2, 3, -1, -1, 4};

// Adds sign * (the local features of one stack) to `a`, in absolute terms (CAM minus XANH).
void stack_features(const Piece* st, int h, int s, int sign, int* a) {
    if (!h) return;
    const Piece tp = st[h - 1];
    const int c = pc(tp);
    const int sg = (c == CAM ? 1 : -1) * sign;
    for (int l = 0; l < h; ++l) {
        const int t = pt(st[l]);
        if (t != VUONG) a[(l == h - 1 ? 0 : 7) + t - 1] += sg;
    }
    const int tt = pt(tp);
    if (tt == VUONG) return;
    const int r = s / 9, rel = c == CAM ? r : 8 - r;
    a[31 + (tt - 1) * 9 + rel] += sg;
    if (ROT_IDX_INC[tt] >= 0 && pf(tp) == init_facing(c)) a[94 + ROT_IDX_INC[tt]] += sg;
}

// Hand features (absolute): per-type prisoners, reserve, number of distinct types in hand.
void hand_features(const Position& p, int* a) {
    for (int i = 14; i <= 22; ++i) a[i] = 0;
    a[100] = 0;
    for (int c = 0; c < 2; ++c) {
        const int sg = c == CAM ? 1 : -1;
        for (int t = 1; t < NPT; ++t) {
            a[14 + t - 1] += sg * p.pris[c][t];
            if (p.pris[c][t]) a[100] += sg;
        }
        a[21] += sg * p.res[c][0];
        a[22] += sg * p.res[c][1];
    }
}

// Features that depend on the whole position (mobility, king zone / danger), stm-relative: f[23..30], f[99].
// Same arithmetic as eval_features; the acccheck dev command compares the two.
void global_features(const Position& pos, int* f) {
    const int us = pos.stm;
    auto sgn = [us](int c) { return c == us ? 1 : -1; };
    int mob[2] = {0, 0}, kattack[2] = {0, 0};
    BB kzone[2], att[2];
    for (int c = 0; c < 2; ++c) {
        const int k = pos.ksq[c];
        if (k < 0) continue;
        const int kr = k / 9, kc = k % 9;
        for (int dr = -1; dr <= 1; ++dr)
            for (int dc = -1; dc <= 1; ++dc) {
                const int r = kr + dr, cc = kc + dc;
                if (r >= 0 && r < 9 && cc >= 0 && cc < 9) kzone[c].set(r * 9 + cc);
            }
    }
    for (int s = 0; s < NSQ; ++s) {
        if (!pos.h[s]) continue;
        const int c = pc(pos.top(s));
        if (kzone[c].test(s)) f[99] += sgn(c);
        const BB t = pos.targets(s);
        att[c] |= t;
        mob[c] += (t & ~pos.occ[c]).popcount();
        kattack[other(c)] += (t & kzone[other(c)]).popcount();
    }
    int hand_n[2] = {0, 0};
    for (int c = 0; c < 2; ++c)
        for (int t = 1; t < NPT; ++t) hand_n[c] += pos.pris[c][t];
    f[23] = mob[us] - mob[other(us)];
    const BB empty = ~(pos.occ[0] | pos.occ[1]);
    for (int c = 0; c < 2; ++c) {
        const int e = other(c);
        const int att_sq = (att[e] & kzone[c]).popcount();
        const int drop_holes = (empty & kzone[c]).popcount();
        const int escapes = (kzone[c] & ~att[e] & ~pos.occ[c]).popcount();
        const int hn = std::min(hand_n[e], 6);
        const int sg = sgn(c);
        f[24] += sg * kattack[c];
        f[25] += sg * att_sq;
        f[26] += sg * hn * drop_holes;
        f[27] += sg * hn * att_sq;
        if (escapes <= 1) {
            f[28] += sg;
            f[29] += sg * hand_n[e];
        }
    }
    f[30] = 1;
}

}  // namespace

EvalAcc::EvalAcc() : st_(MAX_PLY + 16) { st_[0].fill(0); }

void EvalAcc::refresh(const Position& p) {
    top_ = 0;
    int* a = st_[0].data();
    std::fill(a, a + EVAL_NW, 0);
    for (int s = 0; s < NSQ; ++s) stack_features(p.stk[s], p.h[s], s, 1, a);
    hand_features(p, a);
}

void EvalAcc::push(const MoveDelta& d, const Position& after) {
    st_[top_ + 1] = st_[top_];
    ++top_;
    int* a = st_[top_].data();
    for (int i = 0; i < d.n; ++i) {
        stack_features(d.c[i].old_stk, d.c[i].old_h, d.c[i].sq, -1, a);
        stack_features(after.stk[d.c[i].sq], after.h[d.c[i].sq], d.c[i].sq, +1, a);
    }
    hand_features(after, a);
}

void EvalAcc::pop() { --top_; }

void EvalAcc::features(const Position& p, int* f) const {
    const int rel = p.stm == CAM ? 1 : -1;
    const int* a = st_[top_].data();
    std::fill(f, f + EVAL_NW, 0);
    for (int i = 0; i < EVAL_NW; ++i) f[i] = a[i] * rel;
    for (int i = 23; i <= 30; ++i) f[i] = 0;
    f[99] = 0;
    global_features(p, f);
}

int EvalAcc::value(const Position& p) const {
    int f[EVAL_NW];
    features(p, f);
    int v = 0;
    for (int i = 0; i < EVAL_NW; ++i) v += EVW[i] * f[i];
    return std::clamp(v, -(VALUE_MATE_BOUND - 1), VALUE_MATE_BOUND - 1);
}

}  // namespace kijin
