// Kijin - Co Long Phuong engine. GPL-3.0.
#include "binfmt.h"

#include <algorithm>
#include <cstring>

namespace kijin {

namespace {
void put16(std::string& o, uint32_t v) { o += char(v & 255); o += char((v >> 8) & 255); }
void put32(std::string& o, uint32_t v) { put16(o, v & 0xFFFF); put16(o, v >> 16); }
}  // namespace

void pack_record(const Position& p, const DataRec& r, std::string& out) {
    put16(out, uint16_t(int16_t(std::clamp(r.score, -32000, 32000))));
    out += char(int8_t(std::clamp(r.result, -1, 1)));
    put16(out, uint16_t(std::clamp(r.ply, 0, 65535)));
    put32(out, r.best);
    uint8_t flags = p.stm == XANH ? 1 : 0;
    if (p.res[CAM][0]) flags |= 2;
    if (p.res[CAM][1]) flags |= 4;
    if (p.res[XANH][0]) flags |= 8;
    if (p.res[XANH][1]) flags |= 16;
    out += char(flags);
    for (int c = 0; c < 2; ++c)
        for (int t = 1; t < NPT; ++t) out += char(p.pris[c][t]);
    uint8_t occ[11] = {};
    for (int s = 0; s < NSQ; ++s)
        if (p.h[s]) occ[s >> 3] |= uint8_t(1 << (s & 7));
    for (uint8_t o : occ) out += char(o);
    for (int s = 0; s < NSQ; ++s)
        for (int l = 0; l < p.h[s]; ++l) out += char(p.stk[s][l] | (l + 1 < p.h[s] ? 0x80 : 0));
}

bool unpack_record(const char*& cur, const char* end, Position& p, DataRec& r) {
    const auto* b = reinterpret_cast<const uint8_t*>(cur);
    const auto* e = reinterpret_cast<const uint8_t*>(end);
    constexpr int HEAD = 24 + 11;
    if (e - b < HEAD) return false;
    r.score = int16_t(b[0] | (b[1] << 8));
    r.result = int8_t(b[2]);
    r.ply = b[3] | (b[4] << 8);
    r.best = b[5] | (b[6] << 8) | (b[7] << 16) | (uint32_t(b[8]) << 24);
    const uint8_t flags = b[9];
    uint8_t pris[2][NPT] = {};
    for (int c = 0; c < 2; ++c)
        for (int t = 1; t < NPT; ++t) pris[c][t] = b[10 + c * 7 + (t - 1)];
    const uint8_t* occ = b + 24;
    b += HEAD;
    // build the LPPN text of the position (the parser validates everything)
    std::string rows[9], board;
    int last_col[9];
    for (int i = 0; i < 9; ++i) last_col[i] = -1;
    auto piece = [](std::string& tok, uint8_t pc_) {
        char ch = PTYPE_CHAR[pc_ & 7];
        if ((pc_ >> 3) & 1) ch = char(ch + 32);
        tok += ch;
        tok += char('0' + ((pc_ >> 4) & 3));
    };
    for (int s = 0; s < NSQ; ++s) {
        if (!((occ[s >> 3] >> (s & 7)) & 1)) continue;
        std::string pcs;
        int h = 0;
        for (;;) {
            if (b >= e || ++h > MAXH) return false;
            const uint8_t byte = *b++;
            piece(pcs, byte);
            if (!(byte & 0x80)) break;
        }
        const int row = s / 9, col = s % 9;
        const int gap = col - (last_col[row] + 1);
        if (gap) rows[row] += char('0' + gap);
        rows[row] += h == 1 ? pcs : "[" + pcs + "]";
        last_col[row] = col;
    }
    for (int row = 0; row < 9; ++row) {
        const int gap = 8 - last_col[row];
        if (gap) rows[row] += char('0' + gap);
        board += rows[row];
        if (row < 8) board += '/';
    }
    std::string txt = "lppn1 " + board + (flags & 1 ? " x " : " c ");
    auto res = [&](bool l, bool pp) { std::string s; if (l) s += 'L'; if (pp) s += 'P'; return s.empty() ? std::string("-") : s; };
    txt += res(flags & 2, flags & 4) + "/" + res(flags & 8, flags & 16) + " ";
    for (int c = 0; c < 2; ++c) {
        std::string s;
        for (int t = 1; t < NPT; ++t) s.append(pris[c][t], PTYPE_CHAR[t]);
        txt += (s.empty() ? "-" : s) + (c == 0 ? "/" : " ");
    }
    txt += std::to_string(r.ply);
    if (!p.set_lppn(txt)) return false;
    cur = reinterpret_cast<const char*>(b);
    return true;
}

}  // namespace kijin
