// Kijin - Co Long Phuong engine. GPL-3.0.
// df-pn mate solver: the attacker (OR node) plays only checking moves, the defender (AND node) every legal
// evasion. A drop can interpose or check from nearly anywhere, so the trees are wide; proof numbers focus the
// search on the narrowest line. Repetition (Dieu 4): a move creating a 3rd occurrence loses for the mover,
// so such a check is not a mating move and such an evasion is not an escape.
#include <algorithm>

#include "search.h"

namespace kijin {

namespace {
constexpr uint32_t INF = 1u << 30;
constexpr int DFPN_MAXPLY = 41;  // path length limit (attacker + defender plies)
inline uint32_t cap(uint64_t v) { return v >= INF ? INF : uint32_t(v); }
}  // namespace

void Worker::dfpn_children(bool or_node, int ply, MoveList& out) {
    out.n = 0;
    const int us = pos_.stm;
    Undo u;
    if (or_node) {
        MoveList ps;
        pos_.gen_pseudo(ps, GEN_BOARD | GEN_CHECK_DROPS);
        for (int i = 0; i < ps.n; ++i) {
            const Move m = ps.m[i];
            if (!pos_.may_give_check(m)) continue;
            pos_.make(m, u);
            const bool ok = !pos_.in_check(us) && pos_.in_check(pos_.stm) && occurrences(pos_.key, ply) < 3;
            pos_.unmake(u);
            if (ok) out.add(m);
        }
    } else {
        MoveList lg;
        pos_.gen_legal(lg);
        for (int i = 0; i < lg.n; ++i) {
            pos_.make(lg.m[i], u);
            const bool rep = occurrences(pos_.key, ply) >= 3;  // the defender would lose by Dieu 4
            pos_.unmake(u);
            if (!rep) out.add(lg.m[i]);
        }
    }
}

void Worker::dfpn_mid(bool or_node, uint32_t thpn, uint32_t thdn, int ply) {
    const uint64_t key = pos_.key;
    {
        const auto it = dfpn_tt_.find(key);
        if (it != dfpn_tt_.end() && (it->second.pn == 0 || it->second.dn == 0 || it->second.pn >= thpn || it->second.dn >= thdn)) return;
    }
    if (++dfpn_nodes_ > dfpn_limit_ || eng_->stop.load(std::memory_order_relaxed)) { dfpn_abort_ = true; return; }
    if ((dfpn_nodes_ & 127) == 0 &&
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - dfpn_start_).count() >= dfpn_ms_) {
        dfpn_abort_ = true;
        return;
    }
    if (ply >= DFPN_MAXPLY) {
        dfpn_tt_[key] = {INF, 0};
        return;
    }
    MoveList ml;
    dfpn_children(or_node, ply, ml);
    if (ml.n == 0) {
        dfpn_tt_[key] = or_node ? DfpnEntry{INF, 0} : DfpnEntry{0, INF};  // no check = no mate; no escape = mate
        return;
    }
    Undo u;
    uint32_t cp[MAX_MOVES], cd[MAX_MOVES];
    for (;;) {
        for (int i = 0; i < ml.n; ++i) {
            pos_.make(ml.m[i], u);
            const auto it = dfpn_tt_.find(pos_.key);
            if (it != dfpn_tt_.end()) { cp[i] = it->second.pn; cd[i] = it->second.dn; }
            else { cp[i] = 1; cd[i] = 1; }
            pos_.unmake(u);
        }
        uint64_t sum_pn = 0, sum_dn = 0;
        uint32_t min_pn = INF, min_dn = INF;
        int bi = 0;
        uint32_t second = INF;
        for (int i = 0; i < ml.n; ++i) {
            sum_pn += cp[i];
            sum_dn += cd[i];
            min_pn = std::min(min_pn, cp[i]);
            min_dn = std::min(min_dn, cd[i]);
            const uint32_t v = or_node ? cp[i] : cd[i];
            const uint32_t bv = or_node ? cp[bi] : cd[bi];
            if (i == 0) continue;
            if (v < bv) { second = bv; bi = i; }
            else if (v < second) second = v;
        }
        const uint32_t pn = or_node ? min_pn : cap(sum_pn);
        const uint32_t dn = or_node ? cap(sum_dn) : min_dn;
        if (pn >= thpn || dn >= thdn || pn == 0 || dn == 0) {
            dfpn_tt_[key] = {pn, dn};
            return;
        }
        uint32_t cthpn, cthdn;
        if (or_node) {
            cthpn = std::min(thpn, second >= INF ? INF : second + 1);
            cthdn = thdn - std::min(thdn, dn - cd[bi]);
        } else {
            cthdn = std::min(thdn, second >= INF ? INF : second + 1);
            cthpn = thpn - std::min(thpn, pn - cp[bi]);
        }
        pos_.make(ml.m[bi], u);
        keys_[ply + 1] = pos_.key;
        dfpn_mid(!or_node, cthpn, cthdn, ply + 1);
        pos_.unmake(u);
        if (dfpn_abort_) {
            dfpn_tt_[key] = {pn, dn};
            return;
        }
    }
}

Move Worker::dfpn_root(uint64_t node_limit, int64_t ms_limit) {
    dfpn_tt_.clear();
    dfpn_nodes_ = 0;
    dfpn_limit_ = node_limit;
    dfpn_ms_ = ms_limit;
    dfpn_start_ = std::chrono::steady_clock::now();
    dfpn_abort_ = false;
    keys_[0] = pos_.key;
    dfpn_mid(true, INF, INF, 0);
    const auto it = dfpn_tt_.find(pos_.key);
    if (it == dfpn_tt_.end() || it->second.pn != 0) return MOVE_NONE;
    MoveList ml;
    dfpn_children(true, 0, ml);
    Undo u;
    for (int i = 0; i < ml.n; ++i) {
        pos_.make(ml.m[i], u);
        const auto c = dfpn_tt_.find(pos_.key);
        const bool proven = c != dfpn_tt_.end() && c->second.pn == 0;
        pos_.unmake(u);
        if (proven) return ml.m[i];
    }
    return MOVE_NONE;
}

}  // namespace kijin
