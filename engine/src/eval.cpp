// Kijin - Co Long Phuong engine. GPL-3.0.
// Hand-crafted evaluation v0: material (board + hands), mobility, king-zone pressure.
#include "search.h"

namespace kijin {

namespace {
constexpr int PV_VALUE[NPT] = {0, 520, 480, 400, 380, 950, 850, 100};
}

int piece_value(int t) { return PV_VALUE[t]; }

int stack_value(const Position& p, int s) {
    int v = 0;
    for (int l = 0; l < p.h[s]; ++l) v += PV_VALUE[pt(p.stk[s][l])];
    return v;
}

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

}  // namespace kijin
