// Kijin - Co Long Phuong engine. GPL-3.0.
// Entry point. Audit / developer commands (one per line on stdin):
//   startpos | lppn <text> | print | moves | perft <d> | divide <d>
//   child <tuple>          -> LPPN after the move (error if illegal)
//   randpos <n> <seed> <maxply>  -> n LPPN lines from random playouts (self-checks hash/undo)
//   selfcheck <n> <seed> <maxply> -> random playouts verifying incremental key and unmake
//   quit
#include <chrono>
#include <cstdint>
#include <iostream>
#include <sstream>
#include <string>

#include "core.h"
#include "search.h"

namespace kijin { void run_protocol(); }

using namespace kijin;

namespace {

uint64_t rng_state = 1;
uint64_t rnd() {
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 7;
    rng_state ^= rng_state << 17;
    return rng_state;
}

Move find_tuple(Position& pos, const std::string& tuple) {
    MoveList ml;
    pos.gen_legal(ml);
    Move want = parse_tuple(tuple);
    if (want == MOVE_NONE) return MOVE_NONE;
    std::string ws = move_tuple(want);
    for (int i = 0; i < ml.n; ++i)
        if (move_tuple(ml.m[i]) == ws) return ml.m[i];
    return MOVE_NONE;
}

// Verifies the incremental key, then make/unmake round trip for every legal move.
bool verify_node(Position& pos, std::string& why) {
    if (pos.compute_key() != pos.key) { why = "incremental key mismatch"; return false; }
    MoveList ml;
    pos.gen_legal(ml);
    const std::string before = pos.lppn();
    const uint64_t k = pos.key;
    Undo u;
    for (int i = 0; i < ml.n; ++i) {
        pos.make(ml.m[i], u);
        if (pos.compute_key() != pos.key) { why = "key after make: " + move_tuple(ml.m[i]); return false; }
        pos.unmake(u);
        if (pos.key != k || pos.lppn() != before) { why = "unmake mismatch: " + move_tuple(ml.m[i]); return false; }
    }
    return true;
}

void random_walk(int n, uint64_t seed, int maxply, bool emit, bool check) {
    rng_state = seed * 0x9E3779B97F4A7C15ULL + 1;
    int produced = 0, games = 0;
    Position pos;
    while (produced < n) {
        pos.set_startpos();
        ++games;
        int len = 1 + int(rnd() % uint64_t(maxply));
        for (int p = 0; p < len && produced < n; ++p) {
            MoveList ml;
            pos.gen_legal(ml);
            if (check) {
                std::string why;
                if (!verify_node(pos, why)) {
                    std::cout << "FAIL " << why << " at " << pos.lppn() << std::endl;
                    return;
                }
            }
            if (emit && (rnd() % 4 == 0 || p == len - 1 || ml.n == 0)) {
                std::cout << pos.lppn() << "\n";
                ++produced;
            } else if (!emit) {
                ++produced;
            }
            if (ml.n == 0) break;
            // Bias towards board moves so stacks / captures appear (drops dominate the raw list).
            Move m = ml.m[rnd() % uint64_t(ml.n)];
            for (int tries = 0; tries < 3 && mv_kind(m) == MK_DROP && !pos.reserve_pending(pos.stm); ++tries)
                m = ml.m[rnd() % uint64_t(ml.n)];
            Undo u;
            pos.make(m, u);
        }
    }
    if (check) std::cout << "OK nodes=" << produced << " games=" << games << std::endl;
}

}  // namespace

int main() {
    std::ios::sync_with_stdio(false);
    init_tables();
    Position pos;
    pos.set_startpos();
    std::string line;
    while (std::getline(std::cin, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::istringstream is(line);
        std::string cmd;
        is >> cmd;
        if (cmd.empty()) continue;
        if (cmd == "quit") break;
        if (cmd == "clp") { run_protocol(); break; }
        if (cmd == "startpos") {
            pos.set_startpos();
        } else if (cmd == "lppn") {
            std::string rest = line.substr(line.find("lppn") + 5), err;
            if (!pos.set_lppn(rest, &err)) std::cout << "error " << err << std::endl;
        } else if (cmd == "print") {
            std::cout << pos.lppn() << std::endl;
        } else if (cmd == "moves") {
            MoveList ml;
            pos.gen_legal(ml);
            for (int i = 0; i < ml.n; ++i) std::cout << move_tuple(ml.m[i]) << "\n";
            std::cout << "end " << ml.n << " check=" << pos.in_check(pos.stm) << std::endl;
        } else if (cmd == "child") {
            std::string tuple = line.substr(6);
            Move m = find_tuple(pos, tuple);
            if (m == MOVE_NONE) { std::cout << "error illegal" << std::endl; continue; }
            Undo u;
            pos.make(m, u);
            std::cout << pos.lppn() << std::endl;
            pos.unmake(u);
        } else if (cmd == "perft" || cmd == "divide") {
            int d = 1;
            is >> d;
            auto t0 = std::chrono::steady_clock::now();
            uint64_t total = 0;
            if (cmd == "divide") {
                MoveList ml;
                pos.gen_legal(ml);
                Undo u;
                for (int i = 0; i < ml.n; ++i) {
                    pos.make(ml.m[i], u);
                    uint64_t c = perft(pos, d - 1);
                    pos.unmake(u);
                    std::cout << move_tuple(ml.m[i]) << ": " << c << "\n";
                    total += c;
                }
            } else {
                total = perft(pos, d);
            }
            double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            std::cout << "perft " << d << " = " << total << " (" << ms << " ms, "
                      << uint64_t(total / (ms / 1000.0 + 1e-9)) << " nps)" << std::endl;
        } else if (cmd == "search" || cmd == "bench") {
            // search <movetime_ms> on the current position | bench <depth> on fixed positions
            int arg = cmd == "search" ? 1000 : 6;
            is >> arg;
            Engine eng;
            Limits lim;
            if (cmd == "search") lim.movetime = arg; else lim.depth = arg;
            uint64_t total = 0, last = 0;
            auto t0 = std::chrono::steady_clock::now();
            auto run = [&](const Position& p) {
                eng.root = p;
                eng.game_counts.clear();
                eng.game_counts[p.key] = 1;
                Move best = eng.think(lim, [&](const SearchInfo& si) {
                    std::cout << "depth " << si.depth << " score " << si.score << " nodes " << si.nodes << " ms " << si.ms << " pv";
                    for (Move m : si.pv) std::cout << " [" << move_tuple(m) << "]";
                    std::cout << "\n";
                    last = si.nodes;
                });
                total += last;
                std::cout << "best " << move_tuple(best) << std::endl;
            };
            if (cmd == "search") run(pos);
            else {
                const char* B[] = {
                    "lppn1 1B2B26/2S2S2V21T21P2/2B2B2B2B21B21/6b02/3B21P23/9/L24b0b0b0b0/3t0x11B11x0/8v0 x -/- TKKXBBB/TSSKKXLB 119",
                    "lppn1 2S2T21x21K3X2/2P2V21t33/2B2B2B21B2B2B2/2B22S21P21/1B27/1l02b04/K11b0b0b0b01b0b0/2T12v03/3B11s12x0 c -/- TKB/SKXLB 94",
                    "lppn1 X2K2S2T2V2T2S2K2X2/1L22P24/B2B2B2B2B2B2B2B2B2/9/9/9/b0b0b0b0b0b0b0b0b0/3p02l02/x0k0s0t0v0t0s0k0x0 c -/- -/- 4",
                };
                for (const char* b : B) {
                    Position p;
                    p.set_lppn(b);
                    eng.clear_hash();
                    run(p);
                }
            }
            double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            std::cout << "bench nodes " << total << " ms " << uint64_t(ms) << " nps " << uint64_t(total / (ms / 1000.0 + 1e-9)) << std::endl;
        } else if (cmd == "randpos" || cmd == "selfcheck") {
            int n = 100, maxply = 200;
            uint64_t seed = 1;
            is >> n >> seed >> maxply;
            random_walk(n, seed, maxply, cmd == "randpos", cmd == "selfcheck");
            if (cmd == "randpos") std::cout << "end" << std::endl;
        } else {
            std::cout << "error unknown command" << std::endl;
        }
    }
    return 0;
}
