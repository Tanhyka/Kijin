// Kijin - Co Long Phuong engine. GPL-3.0.
// "clpbin1": compact binary training records (variable length, self-delimiting, little endian).
//   file   : magic "CLPBIN1\n" then records back to back
//   record : i16 score (side to move, cp) | i8 result (side to move: 1 win, 0 draw, -1 loss) |
//            u16 ply | u32 best move (Move layout of core.h, 0 = none) | u8 flags | u8 prisoners[2][7] |
//            u8[11] occupancy bitmap (81 bits, bit s = square s) |
//            pieces of the occupied squares in square order, bottom to top, one byte each
//            (type | colour<<3 | facing<<4; bit 7 set = another piece of the same stack follows)
//   flags  : bit0 side to move is XANH; bit1/2 CAM reserve LONG/PHUONG; bit3/4 XANH reserve LONG/PHUONG
// Mirrored by tools/clpbin.py.
#pragma once
#include <string>

#include "core.h"

namespace kijin {

constexpr const char* CLPBIN_MAGIC = "CLPBIN1\n";

struct DataRec {
    int score = 0;
    int result = 0;
    int ply = 0;
    Move best = MOVE_NONE;
};

// Appends one record for `p` to `out`.
void pack_record(const Position& p, const DataRec& r, std::string& out);
// Reads one record starting at `cur` (advanced past it). False on truncated / invalid data.
bool unpack_record(const char*& cur, const char* end, Position& p, DataRec& r);

}  // namespace kijin
