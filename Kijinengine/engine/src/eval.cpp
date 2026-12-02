// Kijin - Co Long Phuong engine. GPL-3.0.
// Hand-crafted evaluation, linear in its weights (tunable by Texel / elmo loss, tools/tune_hce.py):
// material (top of stack, under the top, hand, reserve), mobility, king-zone danger, king safety against
// drops (KS2: 5x5 zone, safe check-drop squares, hand x undefended squares, a one-hot danger table).
#include "search.h"

#include <algorithm>

namespace kijin {


// Weight layout (see eval_features): [0..7) top material T..B, [7..14) under-top material,
// [14..21) hand, [21..23) reserve LONG/PHUONG, 23 mobility, 24..30 danger terms, 30 tempo, [31..94) ranks,
// [94..99) facing, 99 own king zone, 100 hand types, [101..106) KS2 terms, [106..122) KS2 danger table.
// Tuned 2026-12-02 (tools/tune_hce.py on data/selfplay/gen2a, files 0..507 train / 508..564 validation,
// 122 features with KS2, data K = 820, model K = 1260 to keep the centipawn scale, lambda 0.33, l2 1e-6;
// val loss 0.62888 -> 0.61903; reports/tune_hce_20261202_0443_gen2a_ks_k1260.json).
int EVW[EVAL_NW] = {
    // top of stack (types TUONG..BINH)
    460, 413, 311, 187, 606, 485, 101,
    // under the top
    483, 334, 102, 30, 338, 319, 93,
    // hand
    495, 345, 530, 327, 575, 515, 105,
    // reserve LONG, PHUONG
    950, 850,
    // mobility
    19,
    // danger: king-zone attacks, attacked zone squares, hand*drop holes, hand*attacked squares,
    // few escapes, few escapes * hand count
    -60, -133, -17, 6, -47, -1,
    // tempo
    143,
    // [31..94) top-piece relative rank tables, types TUONG..BINH x 9 ranks (0 = own back rank)
    129, 109, -1, -75, -237, -15, -2, 2, 24,
    32, 19, -15, 12, -77, 14, -5, -7, -4,
    -90, -98, -18, -1, 51, -5, 149, -18, 26,
    -12, 17, -12, 59, -28, -86, 2, 0, 113,
    28, -67, 6, 60, -32, 6, -16, -21, 24,
    -79, -25, 10, 23, -2, 12, -1, -3, 18,
    -45, -39, 26, -29, -34, -7, 27, 29, 91,
    // [94..99) rotatable top piece facing the opponent (initial facing), TUONG SI KI XA BINH
    43, -1, 6, -6, 0,
    // 99 own pieces (tops) in own king zone, 100 distinct piece types in hand
    87, 169,
    // king safety v2 (KS2): 101 attacks into the 5x5 zone, 102/103 safe check-drop squares near (3x3) / far,
    // 104 min(enemy hand, 18) * undefended 5x5 squares, 105 (5x5 attacks)^2 / 8
    -55, -92, -49, -14, 12,
    // [106..122) danger table, one-hot of the clamped danger index
    22, 51, 41, 6, -8, -34, -44, -37, -20, -14, -8, 1, 1, 5, 9, 31,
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

namespace {

// King-safety geometry (KS2). zone1 = 3x3 around the king, zone2 = 5x5 (both clipped to the board).
// chk[t][k] = squares from which a stepper / jumper of type t, dropped with SOME facing, attacks k
// (union over the 4 facings; drops choose their facing freely). Built from the rule vectors (ref/rule.md
// section 3), so it does not depend on core.cpp's runtime tables.
struct KsTables {
    BB zone1[NSQ], zone2[NSQ];
    BB chk[NPT][NSQ];
    KsTables() {
        static constexpr int V[NPT][6][2] = {
            {},
            {{-1, 0}, {-1, -1}, {-1, 1}, {0, -1}, {0, 1}, {1, 0}},  // TUONG
            {{-1, 0}, {-1, -1}, {-1, 1}, {1, -1}, {1, 1}},          // SI
            {{-2, -1}, {-2, 1}, {2, 0}, {2, -2}, {2, 2}},           // KI
            {},
            {},
            {},
            {{-1, 0}},  // BINH
        };
        static constexpr int NV[NPT] = {0, 6, 5, 5, 0, 0, 0, 1};
        for (int k = 0; k < NSQ; ++k) {
            const int kr = k / 9, kc = k % 9;
            for (int dr = -2; dr <= 2; ++dr)
                for (int dc = -2; dc <= 2; ++dc) {
                    const int r = kr + dr, c = kc + dc;
                    if (r < 0 || r > 8 || c < 0 || c > 8) continue;
                    zone2[k].set(r * 9 + c);
                    if (dr >= -1 && dr <= 1 && dc >= -1 && dc <= 1) zone1[k].set(r * 9 + c);
                }
            for (int t = 1; t < NPT; ++t)
                for (int i = 0; i < NV[t]; ++i)
                    for (int f = 0; f < 4; ++f) {
                        int dr = V[t][i][0], dc = V[t][i][1];
                        for (int j = 0; j < f; ++j) {  // rotate_cw applied f times
                            const int ndr = dc, ndc = -dr;
                            dr = ndr;
                            dc = ndc;
                        }
                        // a piece on s = k - (dr, dc) attacks k
                        const int r = kr - dr, c = kc - dc;
                        if (r >= 0 && r < 9 && c >= 0 && c < 9) chk[t][k].set(r * 9 + c);
                    }
        }
    }
};
const KsTables KS;

constexpr int KS_TABLE = 106;  // first index of the danger table
constexpr int KS_TABLE_N = 16;
constexpr int KS_DIV = 3;  // danger units per table entry

// The whole feature vector (LOCAL = true) or only the features that depend on the whole position
// (mobility, king zone / danger, tempo: f[23..30], f[99], f[101..]) for EvalAcc. One implementation, so
// eval_features and the incremental evaluator cannot drift apart. Side-to-move relative (us - them).
template <bool LOCAL>
void features_impl(const Position& pos, int* f) {
    const int us = pos.stm;
    auto sgn = [us](int c) { return c == us ? 1 : -1; };
    int mob[2] = {0, 0}, kattack[2] = {0, 0}, kattack2[2] = {0, 0};
    BB kzone[2], kzone2[2], att[2], attnk[2];
    for (int c = 0; c < 2; ++c) {
        const int k = pos.ksq[c];
        if (k < 0) continue;
        kzone[c] = KS.zone1[k];
        kzone2[c] = KS.zone2[k];
    }
    for (int s = 0; s < NSQ; ++s) {
        if (!pos.h[s]) continue;
        const Piece tp = pos.top(s);
        const int c = pc(tp);
        const int tt = pt(tp);
        if constexpr (LOCAL) {
            for (int l = 0; l < pos.h[s]; ++l) {
                const int t = pt(pos.stk[s][l]);
                if (t == VUONG) continue;
                f[(l == pos.h[s] - 1 ? 0 : 7) + t - 1] += sgn(c);
            }
            if (tt != VUONG) {
                const int r = s / 9, rel = c == CAM ? r : 8 - r;
                f[31 + (tt - 1) * 9 + rel] += sgn(c);
                static constexpr int ROT_IDX[NPT] = {-1, 0, 1, 2, 3, -1, -1, 4};
                if (ROT_IDX[tt] >= 0 && pf(tp) == init_facing(c)) f[94 + ROT_IDX[tt]] += sgn(c);
            }
        }
        if (kzone[c].test(s)) f[99] += sgn(c);
        const BB t = pos.targets(s);
        att[c] |= t;
        if (tt != VUONG) attnk[c] |= t;
        mob[c] += (t & ~pos.occ[c]).popcount();
        kattack[other(c)] += (t & kzone[other(c)]).popcount();
        kattack2[other(c)] += (t & kzone2[other(c)]).popcount();
    }
    int hand_n[2] = {0, 0};
    for (int c = 0; c < 2; ++c) {
        for (int t = 1; t < NPT; ++t) {
            hand_n[c] += pos.pris[c][t];
            if constexpr (LOCAL) {
                f[14 + t - 1] += sgn(c) * pos.pris[c][t];
                if (pos.pris[c][t]) f[100] += sgn(c);
            }
        }
        if constexpr (LOCAL) {
            f[21] += sgn(c) * pos.res[c][0];
            f[22] += sgn(c) * pos.res[c][1];
        }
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

        // KS2. Safe check drops: squares where the opponent can drop a piece from its hand (empty or its
        // own non-king stack) that attacks our king, and which we cannot recapture: not attacked by our
        // non-king pieces, and near the king only if the king itself cannot take (the square is covered
        // by the opponent).
        const int k = pos.ksq[c];
        if (k < 0) continue;
        BB chk;
        const uint8_t* hand = pos.pris[e];
        if (hand[TUONG]) chk |= KS.chk[TUONG][k];
        if (hand[SI]) chk |= KS.chk[SI][k];
        if (hand[KI]) chk |= KS.chk[KI][k];
        if (hand[BINH]) chk |= KS.chk[BINH][k];
        // sliders: rays from the king up to and including the first occupied square (any facing for XA)
        if (hand[XA] | hand[LONG]) chk |= pos.targets_of(mkpiece(LONG, e, init_facing(e)), k);
        if (hand[PHUONG]) chk |= pos.targets_of(mkpiece(PHUONG, e, init_facing(e)), k);
        BB droppable = ~pos.occ[c];
        if (pos.ksq[e] >= 0) droppable.reset(pos.ksq[e]);
        const BB safe = chk & droppable & ~attnk[c] & ~(kzone[c] & ~att[e]);
        const int near = (safe & kzone[c]).popcount();
        const int far = (safe & ~kzone[c]).popcount();
        const int undef2 = (kzone2[c] & ~pos.occ[c] & ~attnk[c]).popcount();
        const int h18 = std::min(hand_n[e], 18);
        f[101] += sg * kattack2[c];
        f[102] += sg * near;
        f[103] += sg * far;
        f[104] += sg * h18 * undef2;
        f[105] += sg * (kattack2[c] * kattack2[c] / 8);
        // danger index: attack units on the 5x5 zone (inner ring counted twice more), safe check drops,
        // the opponent's hand and a nearly trapped king; one-hot of the clamped index (a lookup table
        // that stays linear in the weights).
        const int units = 2 * kattack[c] + kattack2[c] + 3 * near + 2 * far + std::min(hand_n[e], 9) + (escapes <= 1 ? 3 : 0);
        f[KS_TABLE + std::min(units / KS_DIV, KS_TABLE_N - 1)] += sg;
    }
    f[30] = 1;
}

}  // namespace

// Feature vector, side-to-move relative (us - them): evaluate(pos) == sum EVW[i] * f[i].
void eval_features(const Position& pos, int* f) {
    std::fill(f, f + EVAL_NW, 0);
    features_impl<true>(pos, f);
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

void global_features(const Position& pos, int* f) { features_impl<false>(pos, f); }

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
    for (int i = 101; i < EVAL_NW; ++i) f[i] = 0;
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
