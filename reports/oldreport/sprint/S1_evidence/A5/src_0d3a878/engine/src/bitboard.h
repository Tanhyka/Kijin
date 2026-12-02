// Kijin - Co Long Phuong engine. GPL-3.0.
// 81-square bitboard split into two 64-bit words (squares 0..63 in lo, 64..80 in hi).
#pragma once
#include <bit>
#include <cstdint>

namespace kijin {

constexpr uint64_t HI_MASK = (1ULL << 17) - 1;

struct BB {
    uint64_t lo = 0, hi = 0;

    constexpr BB() = default;
    constexpr BB(uint64_t l, uint64_t h) : lo(l), hi(h) {}

    static constexpr BB square(int s) { return s < 64 ? BB(1ULL << s, 0) : BB(0, 1ULL << (s - 64)); }
    static constexpr BB all() { return BB(~0ULL, HI_MASK); }

    constexpr bool test(int s) const { return s < 64 ? ((lo >> s) & 1) : ((hi >> (s - 64)) & 1); }
    constexpr void set(int s) {
        if (s < 64) lo |= 1ULL << s; else hi |= 1ULL << (s - 64);
    }
    constexpr void reset(int s) {
        if (s < 64) lo &= ~(1ULL << s); else hi &= ~(1ULL << (s - 64));
    }
    constexpr bool any() const { return (lo | hi) != 0; }
    constexpr explicit operator bool() const { return any(); }
    constexpr BB operator&(BB o) const { return {lo & o.lo, hi & o.hi}; }
    constexpr BB operator|(BB o) const { return {lo | o.lo, hi | o.hi}; }
    constexpr BB operator^(BB o) const { return {lo ^ o.lo, hi ^ o.hi}; }
    constexpr BB operator~() const { return {~lo, ~hi & HI_MASK}; }
    constexpr BB& operator&=(BB o) { lo &= o.lo; hi &= o.hi; return *this; }
    constexpr BB& operator|=(BB o) { lo |= o.lo; hi |= o.hi; return *this; }
    constexpr BB& operator^=(BB o) { lo ^= o.lo; hi ^= o.hi; return *this; }
    constexpr bool operator==(const BB&) const = default;

    int popcount() const { return std::popcount(lo) + std::popcount(hi); }
    // Removes and returns the lowest set square. Precondition: any().
    int pop_lsb() {
        if (lo) {
            int s = std::countr_zero(lo);
            lo &= lo - 1;
            return s;
        }
        int s = 64 + std::countr_zero(hi);
        hi &= hi - 1;
        return s;
    }
    int lsb() const { return lo ? std::countr_zero(lo) : 64 + std::countr_zero(hi); }
};

}  // namespace kijin
