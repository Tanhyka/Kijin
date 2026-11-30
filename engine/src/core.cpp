// Kijin - Co Long Phuong engine. GPL-3.0.
#include "core.h"

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <vector>

namespace kijin {

const char* const PTYPE_NAME[NPT] = {"VUONG", "TUONG", "SI", "KI", "XA", "LONG", "PHUONG", "BINH"};
const char PTYPE_CHAR[NPT] = {'V', 'T', 'S', 'K', 'X', 'L', 'P', 'B'};

namespace {

// Directions: 0 up, 1 right, 2 down, 3 left (== facing), 4 up-left, 5 up-right, 6 down-left, 7 down-right.
constexpr int DR[8] = {-1, 0, 1, 0, -1, -1, 1, 1};
constexpr int DC[8] = {0, 1, 0, -1, -1, 1, -1, 1};

uint8_t ray_len[8][NSQ];
uint8_t ray_sq[8][NSQ][8];
BB step_att[NPT][4][NSQ];  // step / jump pieces, by facing
BB rev_att[NPT][4][NSQ];   // squares from which a (type, facing) piece attacks the square

uint64_t Z_st[NSQ][64];
uint64_t Z_pris[2][NPT][41];
uint64_t Z_res[2][2];
uint64_t Z_side;

constexpr bool is_slider(int t) { return t == XA || t == LONG || t == PHUONG; }

struct Vec { int r, c; };
// Base vectors at facing 0 (forward = up), from ref/rule.md section 3.
const std::vector<Vec> BASE[NPT] = {
    {{-1, -1}, {-1, 0}, {-1, 1}, {0, -1}, {0, 1}, {1, -1}, {1, 0}, {1, 1}},  // VUONG
    {{-1, 0}, {-1, -1}, {-1, 1}, {0, -1}, {0, 1}, {1, 0}},                   // TUONG
    {{-1, 0}, {-1, -1}, {-1, 1}, {1, -1}, {1, 1}},                           // SI
    {{-2, -1}, {-2, 1}, {2, 0}, {2, -2}, {2, 2}},                            // KI (jump)
    {},                                                                      // XA (slider)
    {},                                                                      // LONG (slider)
    {},                                                                      // PHUONG (slider)
    {{-1, 0}},                                                               // BINH
};

Vec rotate_cw(Vec v, int t) {
    switch (t & 3) {
        case 1: return {v.c, -v.r};
        case 2: return {-v.r, -v.c};
        case 3: return {-v.c, v.r};
        default: return v;
    }
}

uint64_t splitmix(uint64_t& s) {
    uint64_t z = (s += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

bool tables_ready = false;

}  // namespace

void init_tables() {
    if (tables_ready) return;
    for (int d = 0; d < 8; ++d)
        for (int s = 0; s < NSQ; ++s) {
            int r = s / 9 + DR[d], c = s % 9 + DC[d], n = 0;
            while (r >= 0 && r < 9 && c >= 0 && c < 9) {
                ray_sq[d][s][n++] = uint8_t(r * 9 + c);
                r += DR[d];
                c += DC[d];
            }
            ray_len[d][s] = uint8_t(n);
        }
    for (int t = 0; t < NPT; ++t)
        for (int f = 0; f < 4; ++f)
            for (int s = 0; s < NSQ; ++s) {
                BB b;
                int ef = rotatable(t) ? f : 0;
                for (Vec v : BASE[t]) {
                    Vec w = rotate_cw(v, ef);
                    int r = s / 9 + w.r, c = s % 9 + w.c;
                    if (r >= 0 && r < 9 && c >= 0 && c < 9) b.set(r * 9 + c);
                }
                step_att[t][f][s] = b;
            }
    for (int t = 0; t < NPT; ++t)
        for (int f = 0; f < 4; ++f)
            for (int s = 0; s < NSQ; ++s) {
                BB b = step_att[t][f][s];
                while (b) rev_att[t][f][b.pop_lsb()].set(s);
            }
    uint64_t seed = 0x4B696A696E434C50ULL;  // "KijinCLP"
    for (auto& a : Z_st) for (auto& x : a) x = splitmix(seed);
    for (auto& a : Z_pris) for (auto& b : a) {
        b[0] = 0;
        for (int i = 1; i < 41; ++i) b[i] = splitmix(seed);
    }
    for (auto& a : Z_res) for (auto& x : a) x = splitmix(seed);
    Z_side = splitmix(seed);
    tables_ready = true;
}

// ---------------------------------------------------------------- position basics

void Position::clear() {
    std::memset(h, 0, sizeof h);
    std::memset(stk, 0, sizeof stk);
    for (auto& b : occ) b = BB();
    for (auto& b : bp) b = BB();
    ksq[0] = ksq[1] = -1;
    std::memset(res, 0, sizeof res);
    std::memset(pris, 0, sizeof pris);
    stm = CAM;
    ply = 0;
    key = 0;
}

void Position::detach(int s) {
    if (h[s]) {
        Piece p = top(s);
        bp[p].reset(s);
        occ[pc(p)].reset(s);
    }
}

void Position::attach(int s) {
    if (h[s]) {
        Piece p = top(s);
        bp[p].set(s);
        occ[pc(p)].set(s);
    }
}

void Position::push(int s, Piece p) {
    key ^= std::rotl(Z_st[s][p], h[s]);
    stk[s][h[s]++] = p;
}

Piece Position::pop(int s) {
    Piece p = stk[s][--h[s]];
    key ^= std::rotl(Z_st[s][p], h[s]);
    return p;
}

void Position::pris_add(int c, int t, int delta) {
    key ^= Z_pris[c][t][pris[c][t]];
    pris[c][t] = uint8_t(pris[c][t] + delta);
    key ^= Z_pris[c][t][pris[c][t]];
}

void Position::res_toggle(int c, int i) {
    res[c][i] ^= 1;
    key ^= Z_res[c][i];
}

uint64_t Position::compute_key() const {
    uint64_t k = 0;
    for (int s = 0; s < NSQ; ++s)
        for (int l = 0; l < h[s]; ++l) k ^= std::rotl(Z_st[s][stk[s][l]], l);
    for (int c = 0; c < 2; ++c) {
        for (int t = 0; t < NPT; ++t) k ^= Z_pris[c][t][pris[c][t]];
        for (int i = 0; i < 2; ++i)
            if (res[c][i]) k ^= Z_res[c][i];
    }
    if (stm == XANH) k ^= Z_side;
    return k;
}

void Position::set_startpos() {
    set_lppn("lppn1 X2K2S2T2V2T2S2K2X2/9/B2B2B2B2B2B2B2B2B2/9/9/9/b0b0b0b0b0b0b0b0b0/9/x0k0s0t0v0t0s0k0x0 c LP/LP -/- 0");
}

// ---------------------------------------------------------------- LPPN

namespace {
int type_of_char(char ch) {
    char u = char(ch >= 'a' && ch <= 'z' ? ch - 32 : ch);
    for (int t = 0; t < NPT; ++t)
        if (PTYPE_CHAR[t] == u) return t;
    return -1;
}
}  // namespace

bool Position::set_lppn(const std::string& text, std::string* err) {
    // all or nothing: a rejected LPPN leaves the current position untouched (F-06)
    Position tmp;
    if (!tmp.parse_lppn(text, err)) return false;
    *this = tmp;
    return true;
}

bool Position::parse_lppn(const std::string& text, std::string* err) {
    auto fail = [&](const char* m) {
        if (err) *err = m;
        return false;
    };
    std::istringstream is(text);
    std::string magic, board, turn, reserve, prisoners, plys;
    if (!(is >> magic >> board >> turn >> reserve >> prisoners)) return fail("missing fields");
    if (!(is >> plys)) plys = "0";
    if (magic != "lppn1") return fail("bad magic");
    clear();
    int r = 0, c = 0;
    for (size_t i = 0; i < board.size(); ++i) {
        char ch = board[i];
        if (ch == '/') {
            if (c != 9) return fail("row width");
            ++r;
            c = 0;
            if (r > 8) return fail("too many rows");
        } else if (ch >= '1' && ch <= '9') {
            c += ch - '0';
            if (c > 9) return fail("row overflow");
        } else if (ch == '[') {
            if (c > 8) return fail("row overflow");
            int s = r * 9 + c;
            ++i;
            while (i < board.size() && board[i] != ']') {
                int t = type_of_char(board[i]);
                if (t < 0 || i + 1 >= board.size() || board[i + 1] < '0' || board[i + 1] > '3') return fail("bad stack piece");
                if (h[s] >= MAXH) return fail("stack too high");
                int col = (board[i] >= 'a') ? XANH : CAM;
                push(s, mkpiece(t, col, board[i + 1] - '0'));
                i += 2;
            }
            if (i >= board.size()) return fail("unterminated stack");
            if (h[s] < 2) return fail("stack needs 2 pieces");
            ++c;
        } else {
            int t = type_of_char(ch);
            if (t < 0 || i + 1 >= board.size() || board[i + 1] < '0' || board[i + 1] > '3') return fail("bad piece");
            if (c > 8) return fail("row overflow");
            int col = (ch >= 'a') ? XANH : CAM;
            push(r * 9 + c, mkpiece(t, col, board[i + 1] - '0'));
            ++i;
            ++c;
        }
    }
    if (r != 8 || c != 9) return fail("board size");
    for (int s = 0; s < NSQ; ++s) {
        if (!h[s]) continue;
        int col = pc(stk[s][0]);
        for (int l = 0; l < h[s]; ++l) {
            if (pc(stk[s][l]) != col) return fail("mixed stack");
            if (pt(stk[s][l]) == VUONG) {
                if (h[s] != 1) return fail("king in stack");
                if (ksq[col] >= 0) return fail("two kings");
                ksq[col] = s;
            }
        }
        attach(s);
    }
    if (turn == "c") stm = CAM;
    else if (turn == "x") { stm = XANH; key ^= Z_side; }
    else return fail("bad turn");
    auto parse_hand = [&](const std::string& f, bool is_res) -> bool {
        size_t slash = f.find('/');
        if (slash == std::string::npos) return false;
        std::string side[2] = {f.substr(0, slash), f.substr(slash + 1)};
        for (int col = 0; col < 2; ++col) {
            if (side[col] == "-") continue;
            for (char ch : side[col]) {
                int t = type_of_char(ch);
                if (t < 0) return false;
                if (is_res) {
                    if (t != LONG && t != PHUONG) return false;
                    int idx = t == LONG ? 0 : 1;
                    if (res[col][idx]) return false;
                    res_toggle(col, idx);
                } else {
                    if (t == VUONG || pris[col][t] >= 40) return false;
                    pris_add(col, t, 1);
                }
            }
        }
        return true;
    };
    if (!parse_hand(reserve, true)) return fail("bad reserve");
    if (!parse_hand(prisoners, false)) return fail("bad prisoners");
    ply = std::atoi(plys.c_str());
    return true;
}

std::string Position::lppn() const {
    std::string out = "lppn1 ";
    for (int r = 0; r < 9; ++r) {
        if (r) out += '/';
        int empty = 0;
        for (int c = 0; c < 9; ++c) {
            int s = r * 9 + c;
            if (!h[s]) { ++empty; continue; }
            if (empty) { out += char('0' + empty); empty = 0; }
            auto tok = [&](Piece p) {
                char ch = PTYPE_CHAR[pt(p)];
                if (pc(p) == XANH) ch = char(ch + 32);
                out += ch;
                out += char('0' + pf(p));
            };
            if (h[s] == 1) tok(stk[s][0]);
            else {
                out += '[';
                for (int l = 0; l < h[s]; ++l) tok(stk[s][l]);
                out += ']';
            }
        }
        if (empty) out += char('0' + empty);
    }
    out += stm == CAM ? " c " : " x ";
    for (int col = 0; col < 2; ++col) {
        std::string s;
        if (res[col][0]) s += 'L';
        if (res[col][1]) s += 'P';
        out += s.empty() ? "-" : s;
        out += col == 0 ? "/" : " ";
    }
    for (int col = 0; col < 2; ++col) {
        std::string s;
        for (int t = 0; t < NPT; ++t) s.append(pris[col][t], PTYPE_CHAR[t]);
        out += s.empty() ? "-" : s;
        out += col == 0 ? "/" : " ";
    }
    out += std::to_string(ply);
    return out;
}

// ---------------------------------------------------------------- attacks

BB Position::targets(int s) const {
    Piece p = top(s);
    int t = pt(p);
    if (!is_slider(t)) return step_att[t][rotatable(t) ? pf(p) : 0][s];
    BB out;
    int d0, d1;
    if (t == XA) d0 = d1 = pf(p);
    else if (t == LONG) { d0 = 0; d1 = 3; }
    else { d0 = 4; d1 = 7; }
    for (int d = d0; d <= d1; ++d)
        for (int i = 0; i < ray_len[d][s]; ++i) {
            int q = ray_sq[d][s][i];
            out.set(q);
            if (h[q]) break;
        }
    return out;
}

bool Position::attacked(int s, int by) const {
    static constexpr int STEPPERS[5] = {VUONG, TUONG, SI, KI, BINH};
    for (int t : STEPPERS)
        for (int f = 0; f < 4; ++f)
            if (bp[mkpiece(t, by, f)] & rev_att[t][f][s]) return true;
    for (int d = 0; d < 8; ++d)
        for (int i = 0; i < ray_len[d][s]; ++i) {
            int q = ray_sq[d][s][i];
            if (!h[q]) continue;
            Piece p = top(q);
            if (pc(p) == by) {
                int t = pt(p);
                if (d < 4 ? (t == LONG || (t == XA && pf(p) == ((d + 2) & 3))) : t == PHUONG) return true;
            }
            break;
        }
    return false;
}

// ---------------------------------------------------------------- move generation

void Position::gen_pseudo(MoveList& ml, int what) const {
    const int us = stm, them = other(us);
    const BB empty = ~(occ[0] | occ[1]);
    BB own_drop;  // friendly squares that accept one more piece: no king, height < MAXH
    {
        BB b = occ[us];
        while (b) {
            int s = b.pop_lsb();
            if (pt(top(s)) != VUONG && h[s] < MAXH) own_drop.set(s);
        }
    }
    const BB drop_ok = empty | own_drop;

    if (reserve_pending(us)) {
        if (!(what & GEN_QUIET_DROPS)) return;  // prelude drops belong to the quiet-drop stage
        const int r = drop_row(us);
        for (int i = 0; i < 2; ++i) {
            if (!res[us][i]) continue;
            const int t = i == 0 ? LONG : PHUONG;
            for (int c = 0; c < 9; ++c)
                if (drop_ok.test(r * 9 + c)) ml.add(mk_move(MK_DROP, NO_SQ, r * 9 + c, t, init_facing(us), 0, true));
        }
        return;
    }

    if (what & GEN_DROPS) {
        const int k = ksq[them];
        BB lines;  // squares on a rank/file/diagonal through the enemy king
        if (k >= 0)
            for (int d = 0; d < 8; ++d)
                for (int i = 0; i < ray_len[d][k]; ++i) lines.set(ray_sq[d][k][i]);
        const int dsel = what & GEN_DROPS;  // CHECK, QUIET or both
        for (int t = 0; t < NPT; ++t) {
            if (!pris[us][t]) continue;
            if (rotatable(t)) {
                for (int f = 0; f < 4; ++f) {
                    BB b = drop_ok;
                    const BB chk = k < 0 ? BB() : (is_slider(t) ? lines : rev_att[t][f][k]);
                    if (dsel == GEN_CHECK_DROPS) b &= chk;
                    else if (dsel == GEN_QUIET_DROPS) b &= ~chk;
                    while (b) ml.add(mk_move(MK_DROP, NO_SQ, b.pop_lsb(), t, f, 0));
                }
            } else {
                BB b = drop_ok;
                const BB chk = k < 0 ? BB() : lines;
                if (dsel == GEN_CHECK_DROPS) b &= chk;
                else if (dsel == GEN_QUIET_DROPS) b &= ~chk;
                while (b) ml.add(mk_move(MK_DROP, NO_SQ, b.pop_lsb(), t, init_facing(us), 0));
            }
        }
    }
    if (!(what & GEN_BOARD)) return;

    BB mine = occ[us];
    while (mine) {
        const int s = mine.pop_lsb();
        const Piece p = top(s);
        const int t = pt(p);
        const bool stack = h[s] > 1;
        const bool rot = rotatable(t);
        BB tg = targets(s);
        while (tg) {
            const int d = tg.pop_lsb();
            bool cap = false, own = false;
            if (h[d]) {
                if (pc(top(d)) == us) own = true;
                else {
                    if (d == ksq[them]) continue;  // the king is never captured
                    cap = true;
                }
            }
            (void)cap;
            bool single = !own || (!stack && t != VUONG && own_drop.test(d));
            if (single) {
                ml.add(mk_move(MK_SINGLE, s, d, t, 0, 0));
                if (rot) {
                    ml.add(mk_move(MK_SINGLE, s, d, t, 0, 1));
                    ml.add(mk_move(MK_SINGLE, s, d, t, 0, 3));
                }
            }
            if (stack && !own) {
                ml.add(mk_move(MK_TEAM, s, d, t, 0, 0));
                if (rot) {
                    ml.add(mk_move(MK_TEAM, s, d, t, 0, 1));
                    ml.add(mk_move(MK_TEAM, s, d, t, 0, 3));
                }
            }
        }
        if (rot) {
            ml.add(mk_move(MK_ROTATE, s, s, t, 0, 1));
            ml.add(mk_move(MK_ROTATE, s, s, t, 0, 3));
        }
    }
}

namespace {
std::atomic<int> g_max_pseudo{0};
}
int max_pseudo_seen() { return g_max_pseudo.load(std::memory_order_relaxed); }

void Position::gen_legal(MoveList& ml, int what) {
    MoveList pseudo;
    gen_pseudo(pseudo, what);
    if (pseudo.n > g_max_pseudo.load(std::memory_order_relaxed)) g_max_pseudo.store(pseudo.n, std::memory_order_relaxed);
    ml.n = 0;
    const int us = stm;
    const bool chk = in_check(us);
    const int k = ksq[us];
    Undo u;
    for (int i = 0; i < pseudo.n; ++i) {
        const Move m = pseudo.m[i];
        if (!chk && k >= 0) {
            // Not in check: only a move that vacates a square on a line through our king, or a king
            // move, can expose the king. Drops and rotations never change enemy attacks; a single
            // move off a stack leaves the square occupied.
            const int kind = mv_kind(m);
            if (kind == MK_DROP || kind == MK_ROTATE) { ml.add(m); continue; }
            const int s = mv_src(m);
            if (mv_ptype(m) != VUONG) {
                if (kind == MK_SINGLE && h[s] > 1) { ml.add(m); continue; }
                const int dr = s / 9 - k / 9, dc = s % 9 - k % 9;
                if (dr != 0 && dc != 0 && dr != dc && dr != -dc) { ml.add(m); continue; }
            }
        }
        make(m, u);
        if (!in_check(us)) ml.add(m);
        unmake(u);
    }
}

// ---------------------------------------------------------------- make / unmake

void Position::make(Move m, Undo& u, MoveDelta* delta) {
    u.key = key;
    u.move = m;
    u.ksq[0] = int8_t(ksq[0]);
    u.ksq[1] = int8_t(ksq[1]);
    u.capN = 0;
    const int us = stm, them = other(us);
    const int kind = mv_kind(m), d = mv_dst(m), rot = mv_rot(m);
    if (delta) {
        delta->n = 0;
        std::memcpy(delta->pris_before, pris, sizeof pris);
        std::memcpy(delta->res_before, res, sizeof res);
        auto snap = [&](int s) {
            SqDelta& c = delta->c[delta->n++];
            c.sq = uint8_t(s);
            c.old_h = h[s];
            std::memcpy(c.old_stk, stk[s], h[s]);
        };
        if (kind == MK_DROP) snap(d);
        else {
            snap(mv_src(m));
            if (kind == MK_SINGLE || kind == MK_TEAM) snap(d);
        }
    }

    switch (kind) {
        case MK_DROP: {
            const int t = mv_ptype(m);
            detach(d);
            push(d, mkpiece(t, us, mv_facing(m)));
            attach(d);
            if (mv_reserve(m)) res_toggle(us, t == LONG ? 0 : 1);
            else pris_add(us, t, -1);
            break;
        }
        case MK_ROTATE: {
            const int s = mv_src(m);
            detach(s);
            Piece p = pop(s);
            push(s, mkpiece(pt(p), us, (pf(p) + rot) & 3));
            attach(s);
            break;
        }
        case MK_SINGLE: {
            const int s = mv_src(m);
            detach(s);
            Piece p = pop(s);
            attach(s);
            if (rot) p = mkpiece(pt(p), us, (pf(p) + rot) & 3);
            detach(d);
            if (h[d] && pc(top(d)) == them)
                while (h[d]) {
                    Piece q = pop(d);
                    u.cap[u.capN++] = q;
                    pris_add(us, pt(q), 1);
                }
            push(d, p);
            attach(d);
            if (pt(p) == VUONG) ksq[us] = d;
            break;
        }
        case MK_TEAM: {
            const int s = mv_src(m);
            const int n = h[s];
            Piece tmp[MAXH];
            detach(s);
            for (int i = n - 1; i >= 0; --i) tmp[i] = pop(s);
            if (rot) tmp[n - 1] = mkpiece(pt(tmp[n - 1]), us, (pf(tmp[n - 1]) + rot) & 3);
            detach(d);
            if (h[d])
                while (h[d]) {
                    Piece q = pop(d);
                    u.cap[u.capN++] = q;
                    pris_add(us, pt(q), 1);
                }
            for (int i = 0; i < n; ++i) push(d, tmp[i]);
            attach(d);
            break;
        }
    }
    stm = them;
    key ^= Z_side;
    ++ply;
}

void Position::unmake(const Undo& u) {
    const Move m = u.move;
    stm = other(stm);
    --ply;
    const int us = stm;
    const int kind = mv_kind(m), d = mv_dst(m), rot = mv_rot(m);
    switch (kind) {
        case MK_DROP: {
            detach(d);
            pop(d);
            attach(d);
            const int t = mv_ptype(m);
            if (mv_reserve(m)) res_toggle(us, t == LONG ? 0 : 1);
            else pris_add(us, t, 1);
            break;
        }
        case MK_ROTATE: {
            const int s = mv_src(m);
            detach(s);
            Piece p = pop(s);
            push(s, mkpiece(pt(p), us, (pf(p) - rot + 4) & 3));
            attach(s);
            break;
        }
        case MK_SINGLE: {
            const int s = mv_src(m);
            detach(d);
            Piece p = pop(d);
            for (int i = u.capN - 1; i >= 0; --i) {
                push(d, u.cap[i]);
                pris_add(us, pt(u.cap[i]), -1);
            }
            attach(d);
            if (rot) p = mkpiece(pt(p), us, (pf(p) - rot + 4) & 3);
            detach(s);
            push(s, p);
            attach(s);
            break;
        }
        case MK_TEAM: {
            const int s = mv_src(m);
            const int n = h[d];
            Piece tmp[MAXH];
            detach(d);
            for (int i = n - 1; i >= 0; --i) tmp[i] = pop(d);
            for (int i = u.capN - 1; i >= 0; --i) {
                push(d, u.cap[i]);
                pris_add(us, pt(u.cap[i]), -1);
            }
            attach(d);
            if (rot) tmp[n - 1] = mkpiece(pt(tmp[n - 1]), us, (pf(tmp[n - 1]) - rot + 4) & 3);
            for (int i = 0; i < n; ++i) push(s, tmp[i]);
            attach(s);
            break;
        }
    }
    ksq[0] = u.ksq[0];
    ksq[1] = u.ksq[1];
    key = u.key;
}

// ---------------------------------------------------------------- audit helpers

std::string move_tuple(Move m) {
    auto sq = [](int s) { return std::to_string(s / 9) + "," + std::to_string(s % 9); };
    std::string out;
    switch (mv_kind(m)) {
        case MK_SINGLE: out = "single " + sq(mv_src(m)) + " " + sq(mv_dst(m)) + " " + PTYPE_NAME[mv_ptype(m)] + " - "; break;
        case MK_TEAM: out = "team " + sq(mv_src(m)) + " " + sq(mv_dst(m)) + " " + PTYPE_NAME[mv_ptype(m)] + " - "; break;
        case MK_ROTATE: out = "rotate " + sq(mv_src(m)) + " - " + PTYPE_NAME[mv_ptype(m)] + " - "; break;
        case MK_DROP:
            out = "drop - " + sq(mv_dst(m)) + " " + PTYPE_NAME[mv_ptype(m)] + " " + std::to_string(mv_facing(m)) + " ";
            break;
    }
    return out + std::to_string(mv_rot(m));
}

Move parse_tuple(const std::string& text) {
    std::istringstream is(text);
    std::string kind, src, dst, ptype, facing, rot;
    if (!(is >> kind >> src >> dst >> ptype >> facing >> rot)) return MOVE_NONE;
    auto sq = [](const std::string& s) -> int {
        if (s == "-") return NO_SQ;
        size_t k = s.find(',');
        if (k == std::string::npos) return -1;
        return std::atoi(s.substr(0, k).c_str()) * 9 + std::atoi(s.substr(k + 1).c_str());
    };
    int t = -1;
    for (int i = 0; i < NPT; ++i)
        if (ptype == PTYPE_NAME[i]) t = i;
    if (t < 0) return MOVE_NONE;
    int r = std::atoi(rot.c_str());
    int f = facing == "-" ? 0 : std::atoi(facing.c_str());
    if (kind == "single") return mk_move(MK_SINGLE, sq(src), sq(dst), t, 0, r);
    if (kind == "team") return mk_move(MK_TEAM, sq(src), sq(dst), t, 0, r);
    if (kind == "rotate") return mk_move(MK_ROTATE, sq(src), sq(src), t, 0, r);
    if (kind == "drop") return mk_move(MK_DROP, NO_SQ, sq(dst), t, f, 0);  // reserve flag fixed by caller
    return MOVE_NONE;
}

uint64_t perft(Position& pos, int depth) {
    MoveList ml;
    pos.gen_legal(ml);
    if (depth <= 1) return depth == 1 ? uint64_t(ml.n) : 1;
    uint64_t n = 0;
    Undo u;
    for (int i = 0; i < ml.n; ++i) {
        pos.make(ml.m[i], u);
        n += perft(pos, depth - 1);
        pos.unmake(u);
    }
    return n;
}

}  // namespace kijin

// ---------------------------------------------------------------- null move / JSON position

#include "json.h"

namespace kijin {

void Position::do_null() {
    stm = other(stm);
    key ^= Z_side;
    ++ply;
}

void Position::undo_null() {
    stm = other(stm);
    key ^= Z_side;
    --ply;
}

namespace {
int type_of_name(const std::string& n) {
    for (int t = 0; t < NPT; ++t)
        if (n == PTYPE_NAME[t]) return t;
    return -1;
}
int color_of_name(const std::string& n) { return n == "CAM" ? CAM : n == "XANH" ? XANH : -1; }
}  // namespace

bool Position::set_json(const Json& v, std::string* err) {
    auto fail = [&](const char* m) {
        if (err) *err = m;
        return false;
    };
    const Json* board = v.get("board");
    const Json* to_move = v.get("to_move");
    const Json* reserve = v.get("reserve");
    const Json* prisoners = v.get("prisoners");
    if (!board || !to_move || !reserve || !prisoners) return fail("position fields");
    if (board->type != Json::Arr || board->arr.size() != NSQ) return fail("board size");
    clear();
    for (int s = 0; s < NSQ; ++s) {
        const Json& st = board->arr[s];
        if (st.type != Json::Arr || st.arr.size() > size_t(MAXH)) return fail("stack");
        for (const Json& p : st.arr) {
            const Json *ty = p.get("type"), *ow = p.get("owner"), *fa = p.get("facing");
            if (!ty || !ow || !fa || ty->type != Json::Str || ow->type != Json::Str || fa->type != Json::Int) return fail("piece");
            int t = type_of_name(ty->s), c = color_of_name(ow->s);
            if (t < 0 || c < 0 || fa->i < 0 || fa->i > 3) return fail("piece value");
            push(s, mkpiece(t, c, int(fa->i)));
        }
        // same checks as set_lppn (F-07): one colour per stack, a king stands alone, one king per side
        for (int l = 0; l < h[s]; ++l) {
            if (pc(stk[s][l]) != pc(stk[s][0])) return fail("mixed stack");
            if (pt(stk[s][l]) == VUONG) {
                const int c = pc(stk[s][l]);
                if (h[s] != 1) return fail("king in stack");
                if (ksq[c] >= 0) return fail("two kings");
                ksq[c] = s;
            }
        }
        attach(s);
    }
    if (to_move->type != Json::Str || color_of_name(to_move->s) < 0) return fail("to_move");
    stm = color_of_name(to_move->s);
    if (stm == XANH) key ^= Z_side;
    for (int c = 0; c < 2; ++c) {
        const char* side = c == CAM ? "CAM" : "XANH";
        const Json* r = reserve->get(side);
        const Json* pz = prisoners->get(side);
        if (!r || !pz || r->type != Json::Arr || pz->type != Json::Arr) return fail("hands");
        for (const Json& x : r->arr) {
            int t = x.type == Json::Str ? type_of_name(x.s) : -1;
            if (t != LONG && t != PHUONG) return fail("reserve type");
            int idx = t == LONG ? 0 : 1;
            if (res[c][idx]) return fail("reserve duplicate");
            res_toggle(c, idx);
        }
        for (const Json& x : pz->arr) {
            int t = x.type == Json::Str ? type_of_name(x.s) : -1;
            if (t < 0 || t == VUONG || pris[c][t] >= 40) return fail("prisoner type");
            pris_add(c, t, 1);
        }
    }
    return true;
}

}  // namespace kijin

namespace kijin {

bool Position::may_give_check(Move m) const {
    const int k = ksq[other(stm)];
    if (k < 0) return false;
    const int kind = mv_kind(m);
    const int d = mv_dst(m);
    auto aligned = [k](int s) {
        const int dr = s / 9 - k / 9, dc = s % 9 - k % 9;
        return dr == 0 || dc == 0 || dr == dc || dr == -dc;
    };
    int t, f;
    if (kind == MK_DROP) {
        t = mv_ptype(m);
        f = mv_facing(m);
    } else {
        const int s = mv_src(m);
        const Piece p = top(s);
        t = pt(p);
        f = (pf(p) + mv_rot(m)) & 3;
        // discovered check: the source square may be vacated (or its top may change)
        if (aligned(s)) return true;
        // a single move off a stack reveals the piece below, which may be a stepper / jumper
        if (kind == MK_SINGLE && h[s] > 1) {
            const Piece b = stk[s][h[s] - 2];
            const int bt = pt(b);
            if (!is_slider(bt) && step_att[bt][rotatable(bt) ? pf(b) : 0][s].test(k)) return true;
        }
    }
    if (is_slider(t)) return aligned(d);
    return step_att[t][rotatable(t) ? f : 0][d].test(k);
}

// ---------------------------------------------------------------- evasion test / mate in one

namespace {
// Direction index (0..7) from a towards b, or -1 if a == b or they share no line.
int dir_between(int a, int b) {
    const int dr = b / 9 - a / 9, dc = b % 9 - a % 9;
    if ((dr == 0 && dc == 0) || (dr != 0 && dc != 0 && dr != dc && dr != -dc)) return -1;
    const int sr = (dr > 0) - (dr < 0), sc = (dc > 0) - (dc < 0);
    for (int d = 0; d < 8; ++d)
        if (DR[d] == sr && DC[d] == sc) return d;
    return -1;
}
// Slide directions of a slider type: [d0, d1].
void slide_dirs(int t, int f, int& d0, int& d1) {
    if (t == XA) d0 = d1 = f;
    else if (t == LONG) { d0 = 0; d1 = 3; }
    else { d0 = 4; d1 = 7; }
}
}  // namespace

BB Position::attackers_to(int s, int by) const {
    static constexpr int STEPPERS[5] = {VUONG, TUONG, SI, KI, BINH};
    BB out;
    for (int t : STEPPERS)
        for (int f = 0; f < 4; ++f) out |= bp[mkpiece(t, by, f)] & rev_att[t][f][s];
    for (int d = 0; d < 8; ++d)
        for (int i = 0; i < ray_len[d][s]; ++i) {
            const int q = ray_sq[d][s][i];
            if (!h[q]) continue;
            const Piece p = top(q);
            if (pc(p) == by) {
                const int t = pt(p);
                if (d < 4 ? (t == LONG || (t == XA && pf(p) == ((d + 2) & 3))) : t == PHUONG) out.set(q);
            }
            break;
        }
    return out;
}

bool Position::attacked_x(int s, int by, int x) const {
    static constexpr int STEPPERS[5] = {VUONG, TUONG, SI, KI, BINH};
    for (int t : STEPPERS)
        for (int f = 0; f < 4; ++f)
            if (bp[mkpiece(t, by, f)] & rev_att[t][f][s]) return true;
    for (int d = 0; d < 8; ++d)
        for (int i = 0; i < ray_len[d][s]; ++i) {
            const int q = ray_sq[d][s][i];
            if (!h[q] || q == x) continue;
            const Piece p = top(q);
            if (pc(p) == by) {
                const int t = pt(p);
                if (d < 4 ? (t == LONG || (t == XA && pf(p) == ((d + 2) & 3))) : t == PHUONG) return true;
            }
            break;
        }
    return false;
}

bool Position::has_evasion() {
    const int us = stm, them = other(us), k = ksq[us];
    const BB chk = k >= 0 ? attackers_to(k, them) : BB();
    if (!chk) {  // precondition violated (not in check): exact fallback
        MoveList ml;
        gen_legal(ml);
        return ml.n > 0;
    }
    const bool single = chk.popcount() == 1;
    const int c = single ? chk.lsb() : -1;
    BB betw;  // empty squares strictly between our king and a sliding checker
    if (single && is_slider(pt(top(c)))) {
        const int d = dir_between(k, c);
        for (int i = 0; ray_sq[d][k][i] != c; ++i) betw.set(ray_sq[d][k][i]);
    }
    if (reserve_pending(us)) {
        // prelude: only reserve drops on our drop row; such a drop helps only by interposing
        BB b = betw;
        while (b)
            if (b.pop_lsb() / 9 == drop_row(us)) return true;
        return false;
    }
    // 1. king moves (never onto own pieces, never onto the enemy king)
    BB kt = step_att[VUONG][0][k] & ~occ[us];
    while (kt) {
        const int d = kt.pop_lsb();
        if (d != ksq[them] && !attacked_x(d, them, k)) return true;
    }
    if (!single) return false;
    // 2. drop on an interposition square: a drop never exposes the king
    if (betw)
        for (int t = 1; t < NPT; ++t)
            if (pris[us][t]) return true;
    // 3. board move capturing the checker or interposing
    BB tgt = betw;
    if (c != ksq[them]) tgt.set(c);
    Undo u;
    while (tgt) {
        const int q = tgt.pop_lsb();
        BB att = attackers_to(q, us);
        att.reset(k);
        while (att) {
            const int s = att.pop_lsb();
            // a single move off a stack leaves s occupied; a source off every king line uncovers nothing
            if (h[s] > 1 || dir_between(k, s) < 0) return true;
            make(mk_move(MK_SINGLE, s, q, pt(top(s)), 0, 0), u);
            const bool ok = !in_check(us);
            unmake(u);
            if (ok) return true;
        }
    }
    return false;
}

Move Position::mate1ply() {
    const int us = stm, them = other(us), k = ksq[them];
    if (k < 0) return MOVE_NONE;
    Undo u;
    auto mates = [&](Move m) {
        make(m, u);
        const bool ok = in_check(them) && !in_check(us) && !has_evasion();
        unmake(u);
        return ok;
    };
    if (reserve_pending(us)) {
        MoveList ml;
        gen_pseudo(ml, GEN_QUIET_DROPS);  // prelude drops
        for (int i = 0; i < ml.n; ++i)
            if (may_give_check(ml.m[i]) && mates(ml.m[i])) return ml.m[i];
        return MOVE_NONE;
    }

    // Free king squares now: neighbours of k without an enemy (to us: their own) piece or our king,
    // not attacked by us. A drop only adds the dropped piece's attacks (and may block our rays), and
    // only the dropped piece can x-ray through k, so if a free square stays uncovered by the dropped
    // piece the king escapes. Valid only if the opponent is not already in check.
    BB freeb;
    bool any_pris = false;
    for (int t = 1; t < NPT; ++t) any_pris |= pris[us][t] != 0;
    if (any_pris && !attacked(k, us)) {
        BB nb = step_att[VUONG][0][k] & ~occ[them];
        while (nb) {
            const int n = nb.pop_lsb();
            if (n != ksq[us] && !attacked(n, us)) freeb.set(n);
        }
    }
    auto droppable = [&](int s) {
        return !h[s] || (pc(top(s)) == us && pt(top(s)) != VUONG && h[s] < MAXH);
    };

    // 1. drops (exact checking squares per type and facing)
    for (int t = 1; t < NPT; ++t) {
        if (!pris[us][t]) continue;
        const bool rot = rotatable(t);
        for (int fi = 0; fi < (rot ? 4 : 1); ++fi) {
            const int f = rot ? fi : init_facing(us);
            BB cand;
            int d0 = 0, d1 = -1;
            if (is_slider(t)) {
                slide_dirs(t, f, d0, d1);
                for (int d = d0; d <= d1; ++d) {
                    const int rd = d < 4 ? (d + 2) & 3 : 11 - d;  // opposite direction (4<->7, 5<->6)
                    for (int i = 0; i < ray_len[rd][k]; ++i) {
                        const int q = ray_sq[rd][k][i];
                        if (droppable(q)) cand.set(q);
                        if (h[q]) break;
                    }
                }
            } else {
                BB b = rev_att[t][f][k];
                while (b) {
                    const int q = b.pop_lsb();
                    if (droppable(q)) cand.set(q);
                }
            }
            while (cand) {
                const int s = cand.pop_lsb();
                BB cover;
                if (is_slider(t)) {
                    for (int d = d0; d <= d1; ++d)
                        for (int i = 0; i < ray_len[d][s]; ++i) {
                            const int q = ray_sq[d][s][i];
                            cover.set(q);
                            if (h[q] && q != k) break;  // x-ray through the king
                        }
                } else {
                    cover = step_att[t][rot ? f : 0][s];
                }
                if (freeb & ~cover) continue;
                const Move m = mk_move(MK_DROP, NO_SQ, s, t, f, 0);
                if (mates(m)) return m;
            }
        }
    }

    // 2. board moves (single / team / rotate) that may give check, generated per piece:
    //    direct check by the moved top piece, discovered check by vacating s (team, or single from
    //    a lone piece), or check by the piece revealed under a stack (single off a stack).
    auto clear_between = [&](int a, int b, int d) {  // squares strictly between a and b (dir d) empty
        for (int i = 0; ray_sq[d][a][i] != b; ++i)
            if (h[ray_sq[d][a][i]]) return false;
        return true;
    };
    // does a slider (type t, facing f) on a line square s, with a clear path, hit k along direction ds (s -> k)?
    auto slider_hits = [](int t, int f, int ds) {
        return ds < 4 ? (t == LONG || (t == XA && f == ds)) : t == PHUONG;
    };
    BB mine = occ[us];
    while (mine) {
        const int s = mine.pop_lsb();
        const Piece p = top(s);
        const int t = pt(p), f0 = pf(p);
        const bool rot = rotatable(t), stack = h[s] > 1;
        const int dk = dir_between(k, s);  // k -> s
        const bool line_clear = dk >= 0 && clear_between(k, s, dk);
        const int ds = dk < 0 ? -1 : (dk < 4 ? (dk + 2) & 3 : 11 - dk);  // s -> k
        bool disc = false;  // vacating s opens one of our sliders onto k
        if (line_clear)
            for (int i = 0; i < ray_len[dk][s]; ++i) {
                const int q = ray_sq[dk][s][i];
                if (!h[q]) continue;
                const Piece b = top(q);
                disc = pc(b) == us && slider_hits(pt(b), pf(b), ds);
                break;
            }
        bool reveal = false;  // single off a stack: the piece below checks from s
        if (stack) {
            const Piece b = stk[s][h[s] - 2];
            const int bt = pt(b);
            reveal = is_slider(bt) ? line_clear && slider_hits(bt, pf(b), ds)
                                   : step_att[bt][rotatable(bt) ? pf(b) : 0][s].test(k);
        }
        auto direct = [&](int d, int f) {  // the top piece on d with facing f may attack k
            if (!is_slider(t)) return step_att[t][rot ? f : 0][d].test(k);
            const int dd = dir_between(d, k);
            return dd >= 0 && slider_hits(t, f, dd);
        };
        static constexpr int ROTS[3] = {0, 1, 3};
        const int nrot = rot ? 3 : 1;
        BB tg = targets(s);
        while (tg) {
            const int d = tg.pop_lsb();
            bool own = false;
            if (h[d]) {
                if (pc(top(d)) == us) own = true;
                else if (d == ksq[them]) continue;
            }
            const bool single_ok = !own || (!stack && t != VUONG && pt(top(d)) != VUONG && h[d] < MAXH);
            const bool team_ok = stack && !own;
            for (int ri = 0; ri < nrot; ++ri) {
                const int r = ROTS[ri];
                const bool dir = direct(d, (f0 + r) & 3);
                if (single_ok && (dir || reveal || (disc && !stack))) {
                    const Move m = mk_move(MK_SINGLE, s, d, t, 0, r);
                    if (mates(m)) return m;
                }
                if (team_ok && (dir || disc)) {
                    const Move m = mk_move(MK_TEAM, s, d, t, 0, r);
                    if (mates(m)) return m;
                }
            }
        }
        if (rot)
            for (int r : {1, 3})
                if (direct(s, (f0 + r) & 3)) {
                    const Move m = mk_move(MK_ROTATE, s, s, t, 0, r);
                    if (mates(m)) return m;
                }
    }
    return MOVE_NONE;
}

}  // namespace kijin
