// Kijin - Co Long Phuong engine. GPL-3.0.
// Rules core: position with stacks, hands, Zobrist keys, move generation, make/unmake, LPPN.
#pragma once
#include <array>
#include <cstdint>
#include <string>

#include "bitboard.h"

namespace kijin {

enum Color : int { CAM = 0, XANH = 1 };
constexpr int other(int c) { return c ^ 1; }

enum PType : int { VUONG = 0, TUONG = 1, SI = 2, KI = 3, XA = 4, LONG = 5, PHUONG = 6, BINH = 7 };
constexpr int NPT = 8;
constexpr int NSQ = 81;
constexpr int MAXH = 38;  // max stack height

constexpr bool rotatable(int t) { return !(t == VUONG || t == LONG || t == PHUONG); }
constexpr int init_facing(int c) { return c == CAM ? 2 : 0; }
constexpr int drop_row(int c) { return c == CAM ? 1 : 7; }

// Piece code: type (3 bits) | color << 3 | facing << 4  -> 0..63
using Piece = uint8_t;
constexpr Piece mkpiece(int t, int c, int f) { return Piece(t | (c << 3) | (f << 4)); }
constexpr int pt(Piece p) { return p & 7; }
constexpr int pc(Piece p) { return (p >> 3) & 1; }
constexpr int pf(Piece p) { return p >> 4; }

enum GenWhat : int { GEN_BOARD = 1, GEN_CHECK_DROPS = 2, GEN_QUIET_DROPS = 4, GEN_DROPS = 6, GEN_ALL = 7 };

enum MKind : int { MK_SINGLE = 0, MK_TEAM = 1, MK_ROTATE = 2, MK_DROP = 3 };

// Move layout: dst 0-6 | src 7-13 | kind 14-15 | ptype 16-18 | facing 19-20 | rot 21-22 | reserve 23
// Rotate: dst == src. Drop: src == 127. MOVE_NONE == 0 can never be a legal move.
using Move = uint32_t;
constexpr Move MOVE_NONE = 0;
constexpr int NO_SQ = 127;
constexpr Move mk_move(int kind, int src, int dst, int ptype, int facing, int rot, bool reserve = false) {
    return Move(dst | (src << 7) | (kind << 14) | (ptype << 16) | (facing << 19) | (rot << 21) | (int(reserve) << 23));
}
constexpr int mv_dst(Move m) { return m & 127; }
constexpr int mv_src(Move m) { return (m >> 7) & 127; }
constexpr int mv_kind(Move m) { return (m >> 14) & 3; }
constexpr int mv_ptype(Move m) { return (m >> 16) & 7; }
constexpr int mv_facing(Move m) { return (m >> 19) & 3; }
constexpr int mv_rot(Move m) { return (m >> 21) & 3; }
constexpr bool mv_reserve(Move m) { return (m >> 23) & 1; }

constexpr int MAX_MOVES = 4096;
struct MoveList {
    Move m[MAX_MOVES];
    int n = 0;
    void add(Move x) {
        if (n < MAX_MOVES) m[n++] = x;  // K-12: never write past the array (limit not reached in any audited position)
    }
};
int max_pseudo_seen();  // largest pseudo-legal list produced so far (diagnostic, see selfcheck)

struct Undo {
    uint64_t key;
    Move move;
    int8_t ksq[2];
    uint8_t capN;
    Piece cap[MAXH];  // captured pieces, popped top -> bottom
};

// What a move changed, for incremental evaluators (P6): the stacks of the touched squares as they were
// BEFORE the move (the new contents are read from the position after it) and the hands before it.
struct SqDelta {
    uint8_t sq;
    uint8_t old_h;
    Piece old_stk[MAXH];
};
struct MoveDelta {
    int n = 0;          // 1 square for drop / rotate, 2 (src, dst) for single / team
    SqDelta c[2];
    uint8_t pris_before[2][NPT];
    uint8_t res_before[2][2];
};

struct Json;

extern const char* const PTYPE_NAME[NPT];  // "VUONG", ...
extern const char PTYPE_CHAR[NPT];         // 'V', 'T', ...

void init_tables();

class Position {
public:
    uint8_t h[NSQ];
    Piece stk[NSQ][MAXH];  // bottom -> top
    BB occ[2];             // squares whose stack belongs to color
    BB bp[64];             // squares by top-piece code
    int ksq[2];            // king squares, -1 if absent
    uint8_t res[2][2];     // reserve [color][0=LONG,1=PHUONG]
    uint8_t pris[2][NPT];  // prisoners [color][type]
    int stm;
    int ply;
    uint64_t key;

    void clear();
    void set_startpos();
    bool set_lppn(const std::string& text, std::string* err = nullptr);
    std::string lppn() const;

    bool empty(int s) const { return h[s] == 0; }
    Piece top(int s) const { return stk[s][h[s] - 1]; }
    bool reserve_pending(int c) const { return (res[c][0] | res[c][1]) != 0; }

    BB targets(int s) const { return targets_of(top(s), s); }  // raw destinations of the top piece on s
    BB targets_of(Piece p, int s) const;  // raw destinations of piece p standing on top of s (current occupancy)
    bool attacked(int s, int by) const;
    bool in_check(int c) const { return ksq[c] >= 0 && attacked(ksq[c], other(c)); }

    // what: GEN_BOARD (single/team/rotate), GEN_CHECK_DROPS (drops that may give check - a superset
    // of checking drops), GEN_QUIET_DROPS (the other drops); GEN_DROPS = both. Default: everything.
    void gen_pseudo(MoveList& ml, int what = GEN_ALL) const;
    void gen_legal(MoveList& ml, int what = GEN_ALL);
    void make(Move m, Undo& u, MoveDelta* delta = nullptr);  // delta: optional record for incremental evaluators
    void unmake(const Undo& u);
    // Cheap superset test: false means the move certainly does not give check.
    bool may_give_check(Move m) const;
    // Top pieces of color `by` whose raw destinations contain s.
    BB attackers_to(int s, int by) const;
    // Side to move is in check: true iff it has at least one legal move (== gen_legal().n > 0).
    // Early exit: king moves, then capture of / interposition against a single checker.
    bool has_evasion();
    // Side to move not in check: a legal move after which the opponent is checkmated, else
    // MOVE_NONE. Exact (finds a checkmate in one whenever one exists). Repetition is not checked.
    Move mate1ply();
    void do_null();    // pass the turn (search only)
    void undo_null();
    bool set_json(const Json& position, std::string* err = nullptr);  // clp.state/1 "position" object

    uint64_t compute_key() const;

private:
    bool parse_lppn(const std::string& text, std::string* err);  // set_lppn body (may leave *this partial)
    bool attacked_x(int s, int by, int x) const;  // attacked(s, by) with square x treated as empty
    void detach(int s);
    void attach(int s);
    void push(int s, Piece p);
    Piece pop(int s);
    void pris_add(int c, int t, int delta);
    void res_toggle(int c, int i);
};

std::string move_tuple(Move m);                 // "single 6,4 5,4 BINH - 0" (audit format)
Move parse_tuple(const std::string& s);          // inverse of move_tuple (MOVE_NONE on error)
uint64_t perft(Position& pos, int depth);

}  // namespace kijin
