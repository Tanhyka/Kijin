// Kijin - Co Long Phuong engine. GPL-3.0.
// Entry point. Audit / developer commands (one per line on stdin):
//   startpos | lppn <text> | print | moves | perft <d> | divide <d>
//   child <tuple>          -> LPPN after the move (error if illegal)
//   randpos <n> <seed> <maxply>  -> n LPPN lines from random playouts (self-checks hash/undo)
//   selfcheck <n> <seed> <maxply> -> random playouts verifying incremental key and unmake
//   NNUE (reports/nnue_v1_spec.md): nnuedump, nnueeval, nnuecheck, nnuerandom, evalfile, usennue
//   quit
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "binfmt.h"
#include "core.h"
#include "nnue.h"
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

struct MateStats {
    uint64_t nodes = 0, check_children = 0, mated_children = 0, mate_nodes = 0;
};
MateStats mstats;
uint64_t keys_checked = 0;  // positions whose incremental key was compared with compute_key()

// has_evasion vs gen_legal on this node (if in check) and on every checking child; mate1ply vs
// brute force (some legal move leaves the opponent in check with no legal move).
bool verify_mate1(Position& pos, std::string& why) {
    ++mstats.nodes;
    MoveList ml;
    pos.gen_legal(ml);
    const std::string before = pos.lppn();
    if (pos.in_check(pos.stm) && pos.has_evasion() != (ml.n > 0)) { why = "has_evasion mismatch (node)"; return false; }
    Undo u;
    bool brute = false;
    for (int i = 0; i < ml.n; ++i) {
        pos.make(ml.m[i], u);
        if (pos.in_check(pos.stm)) {
            ++mstats.check_children;
            MoveList ev;
            pos.gen_legal(ev);
            const bool he = pos.has_evasion();
            if (he != (ev.n > 0)) {
                why = "has_evasion mismatch after " + move_tuple(ml.m[i]) + " child " + pos.lppn();
                pos.unmake(u);
                return false;
            }
            if (ev.n == 0) { brute = true; ++mstats.mated_children; }
        }
        pos.unmake(u);
    }
    if (pos.lppn() != before) { why = "has_evasion changed the position"; return false; }
    if (pos.in_check(pos.stm)) return true;
    const Move m = pos.mate1ply();
    if (pos.lppn() != before) { why = "mate1ply changed the position"; return false; }
    if (brute) ++mstats.mate_nodes;
    if ((m != MOVE_NONE) != brute) {
        why = std::string("mate1ply ") + (brute ? "missed a mate" : "false mate " + move_tuple(m));
        return false;
    }
    if (m != MOVE_NONE) {
        bool legal = false;
        for (int i = 0; i < ml.n; ++i) legal |= ml.m[i] == m;
        if (!legal) { why = "mate1ply returned an illegal move " + move_tuple(m); return false; }
        pos.make(m, u);
        MoveList ev;
        pos.gen_legal(ev);
        const bool ok = pos.in_check(pos.stm) && ev.n == 0;
        pos.unmake(u);
        if (!ok) { why = "mate1ply move does not mate " + move_tuple(m); return false; }
    }
    return true;
}

// LPPN of the left-right mirror image (columns reversed, facing 1 <-> 3).
std::string mirror_lppn(const Position& p) {
    std::string txt = p.lppn();
    // rebuild the board field row by row from the stacks
    std::string board;
    for (int r = 0; r < 9; ++r) {
        if (r) board += '/';
        int empty = 0;
        for (int c = 0; c < 9; ++c) {
            const int s = r * 9 + (8 - c);
            if (!p.h[s]) { ++empty; continue; }
            if (empty) { board += char('0' + empty); empty = 0; }
            auto tok = [&](Piece q) {
                char ch = PTYPE_CHAR[pt(q)];
                if (pc(q) == XANH) ch = char(ch + 32);
                const int f = pf(q);
                board += ch;
                board += char('0' + (f == 1 ? 3 : f == 3 ? 1 : f));
            };
            if (p.h[s] == 1) tok(p.stk[s][0]);
            else {
                board += '[';
                for (int l = 0; l < p.h[s]; ++l) tok(p.stk[s][l]);
                board += ']';
            }
        }
        if (empty) board += char('0' + empty);
    }
    const size_t a = txt.find(' ') + 1, b = txt.find(' ', a);
    return txt.substr(0, a) + board + txt.substr(b);
}

// Verifies the incremental key, then make/unmake round trip for every legal move.
bool verify_node(Position& pos, std::string& why) {
    if (!verify_mate1(pos, why)) return false;
    if (pos.compute_key() != pos.key) { why = "incremental key mismatch"; return false; }
    MoveList ml;
    pos.gen_legal(ml);
    const std::string before = pos.lppn();
    const uint64_t k = pos.key;
    Undo u;
    {
        // staged generation must partition the full legal list; check-drops must contain every checking drop
        MoveList b, d, c;
        MoveList q;
        pos.gen_legal(b, GEN_BOARD);
        pos.gen_legal(d, GEN_DROPS);
        pos.gen_legal(c, GEN_CHECK_DROPS);
        pos.gen_legal(q, GEN_QUIET_DROPS);
        if (b.n + d.n != ml.n || c.n + q.n != d.n) { why = "staged generation count mismatch"; return false; }
        for (int i = 0; i < d.n; ++i) {
            pos.make(d.m[i], u);
            const bool chk = pos.in_check(pos.stm);
            pos.unmake(u);
            bool in_c = false;
            for (int j = 0; j < c.n; ++j) in_c |= c.m[j] == d.m[i];
            if (chk && !in_c) { why = "checking drop missing from GEN_CHECK_DROPS: " + move_tuple(d.m[i]); return false; }
            if (chk != (pos.may_give_check(d.m[i]) && chk)) { why = "may_give_check false negative"; return false; }
        }
        for (int i = 0; i < b.n; ++i) {
            pos.make(b.m[i], u);
            const bool chk = pos.in_check(pos.stm);
            pos.unmake(u);
            if (chk && !pos.may_give_check(b.m[i])) { why = "may_give_check false negative: " + move_tuple(b.m[i]); return false; }
        }
    }
    for (int i = 0; i < ml.n; ++i) {
        pos.make(ml.m[i], u);
        ++keys_checked;
        if (pos.compute_key() != pos.key) { why = "key after make: " + move_tuple(ml.m[i]); return false; }
        pos.unmake(u);
        if (pos.key != k || pos.lppn() != before) { why = "unmake mismatch: " + move_tuple(ml.m[i]); return false; }
    }
    return true;
}

// Returns false after printing a FAIL line (the process then exits with code 1, F-05).
bool random_walk(int n, uint64_t seed, int maxply, bool emit, bool check, bool mate_only = false) {
    rng_state = seed * 0x9E3779B97F4A7C15ULL + 1;
    mstats = MateStats();
    keys_checked = 0;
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
                if (!(mate_only ? verify_mate1(pos, why) : verify_node(pos, why))) {
                    std::cout << "FAIL " << why << " at " << pos.lppn() << std::endl;
                    return false;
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
    if (check)
        std::cout << "OK nodes=" << produced << " games=" << games << " mate1: checked=" << mstats.nodes
                  << " check_children=" << mstats.check_children << " mated_children=" << mstats.mated_children
                  << " mate_nodes=" << mstats.mate_nodes << " mismatches=0 keys_checked=" << keys_checked
                  << " maxmoves=" << max_pseudo_seen() << std::endl;
    return true;
}


// ---------------------------------------------------------------- NNUE data helpers

// Expands directory arguments into their *.txt files (sorted); other arguments are kept as given.
std::vector<std::string> expand_inputs(const std::vector<std::string>& args) {
    std::vector<std::string> out;
    for (const std::string& a : args) {
        std::error_code ec;
        if (std::filesystem::is_directory(a, ec)) {
            std::vector<std::string> v;
            for (const auto& e : std::filesystem::directory_iterator(a, ec))
                if (e.is_regular_file() && e.path().extension() == ".txt") v.push_back(e.path().string());
            std::sort(v.begin(), v.end());
            out.insert(out.end(), v.begin(), v.end());
        } else {
            out.push_back(a);
        }
    }
    return out;
}

bool parse_int_strict(const std::string& s, int& v) {
    if (s.empty()) return false;
    char* end = nullptr;
    const long x = std::strtol(s.c_str(), &end, 10);
    if (end != s.c_str() + s.size() || x < -1000000000L || x > 1000000000L) return false;
    v = int(x);
    return true;
}

struct LabelStats {
    uint64_t lines = 0, bad = 0, big = 0, dups = 0, ok = 0, files = 0, missing = 0;
};

// Reads "lppn|score|result[|ply|move]" lines; skips lines that fail to parse, |score| >= 10000 and
// positions already seen in this run (Zobrist key). nnuedump and nnueeval share this filter, so the
// i-th nnueeval line corresponds to the i-th KJFEAT record of a dump of the same files (spec 7).
// f(pos, score, result) returns false to stop.
template <class F>
void read_labelled(const std::vector<std::string>& files, LabelStats& st, F&& f) {
    std::unordered_set<uint64_t> seen;
    Position p;
    for (const std::string& fn : files) {
        std::ifstream fi(fn, std::ios::binary);
        if (!fi) { ++st.missing; continue; }
        ++st.files;
        for (std::string l; std::getline(fi, l);) {
            while (!l.empty() && (l.back() == '\n' || l.back() == '\r')) l.pop_back();
            if (l.empty()) continue;
            ++st.lines;
            const size_t a = l.find('|');
            const size_t b = a == std::string::npos ? a : l.find('|', a + 1);
            if (b == std::string::npos) { ++st.bad; continue; }
            const size_t e = l.find('|', b + 1);
            int score = 0, result = 0;
            if (!parse_int_strict(l.substr(a + 1, b - a - 1), score) ||
                !parse_int_strict(l.substr(b + 1, e == std::string::npos ? std::string::npos : e - b - 1), result) || result < -1 ||
                result > 1 || !p.set_lppn(l.substr(0, a))) {
                ++st.bad;
                continue;
            }
            if (std::abs(score) >= 10000) { ++st.big; continue; }
            if (!seen.insert(p.key).second) { ++st.dups; continue; }
            ++st.ok;
            if (!f(p, score, result)) return;
        }
    }
}

}  // namespace

int main() {
    std::ios::sync_with_stdio(false);
    init_tables();
    nnue::load_default_once();  // kijin.nn next to the exe, if present and valid
    Position pos;
    pos.set_startpos();
    int exit_code = 0;  // 1 once any self-check printed FAIL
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
            const size_t at = line.find("lppn") + 5;  // "lppn" alone: no argument (F-03)
            std::string rest = at < line.size() ? line.substr(at) : std::string(), err;
            if (!pos.set_lppn(rest, &err)) std::cout << "error " << err << std::endl;
        } else if (cmd == "print") {
            std::cout << pos.lppn() << std::endl;
        } else if (cmd == "key") {
            // key: incremental Zobrist key and the key recomputed from scratch (test hook)
            std::cout << "key " << pos.key << " compute " << pos.compute_key() << std::endl;
        } else if (cmd == "moves") {
            MoveList ml;
            pos.gen_legal(ml);
            for (int i = 0; i < ml.n; ++i) std::cout << move_tuple(ml.m[i]) << "\n";
            std::cout << "end " << ml.n << " check=" << pos.in_check(pos.stm) << std::endl;
        } else if (cmd == "child") {
            std::string tuple = line.size() > 6 ? line.substr(6) : std::string();  // F-03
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
                eng.new_search();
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
        } else if (cmd == "features") {
            // features <in> <out>: "lppn|score|result" lines -> "score result f0 .. f{EVAL_NW-1}"
            // (positions in check are skipped). Used by tools/tune_hce.py.
            std::string in, out;
            is >> in >> out;
            std::ifstream fi(in, std::ios::binary);
            std::ofstream fo(out, std::ios::binary | std::ios::app);
            if (!fi || !fo) { std::cout << "error cannot open" << std::endl; continue; }
            uint64_t n = 0, skipped = 0;
            std::string l;
            while (std::getline(fi, l)) {
                while (!l.empty() && (l.back() == '\n' || l.back() == '\r')) l.pop_back();
                // "lppn|score|result" (gen0/gen1) or "lppn|score|result|ply|move" (newer)
                const size_t a = l.find('|');
                const size_t b = a == std::string::npos ? a : l.find('|', a + 1);
                if (a == std::string::npos || b == std::string::npos) { ++skipped; continue; }
                const size_t e = l.find('|', b + 1);
                Position p;
                if (!p.set_lppn(l.substr(0, a)) || p.in_check(p.stm)) { ++skipped; continue; }
                int f[EVAL_NW];
                eval_features(p, f);
                fo << l.substr(a + 1, b - a - 1) << ' ' << l.substr(b + 1, e == std::string::npos ? std::string::npos : e - b - 1);
                for (int i = 0; i < EVAL_NW; ++i) fo << ' ' << f[i];
                fo << '\n';
                ++n;
            }
            fo.close();
            std::cout << "features " << n << " skipped " << skipped << std::endl;
        } else if (cmd == "gensfen") {
            // gensfen <games> <nodes> <seed> <outfile> [random_plies] [open_limit=cp] [adj=cp] [skip_caps=0|1] [bin=0|1]
            // Self-play data: one line per position "lppn|score|result|ply|move", score from the side to
            // move (search, cp), result from the side to move (1 win, 0 draw, -1 loss).
            //   open_limit  discard a game whose first searched position is outside +-open_limit (balanced openings)
            //   adj         adjudicate a win after 4 searched plies in a row with |score| >= adj
            //   skip_caps   do not record positions whose best move is a capture (default 1: noisy labels)
            //   bin         write clpbin1 records (binfmt.h) instead of text
            // Dieu 5 (Thien Nhat Hoa): when every legal move makes a 3rd occurrence the game is a draw (D-01).
            int games = 10, random_plies = 8, open_limit = 0, adj = 0;
            bool skip_caps = true, bin_out = false;
            uint64_t nodes = 20000, seed = 1;
            std::string out;
            is >> games >> nodes >> seed >> out >> random_plies;
            for (std::string kv; is >> kv;) {
                const size_t eq = kv.find('=');
                if (eq == std::string::npos) continue;
                const int v = std::atoi(kv.c_str() + eq + 1);
                const std::string k = kv.substr(0, eq);
                if (k == "open_limit") open_limit = v;
                else if (k == "adj") adj = v;
                else if (k == "skip_caps") skip_caps = v != 0;
                else if (k == "bin") bin_out = v != 0;
            }
            const bool fresh_file = !std::filesystem::exists(out) || std::filesystem::file_size(out) == 0;
            std::ofstream fo(out, std::ios::binary | std::ios::app);
            if (!fo) { std::cout << "error cannot open " << out << std::endl; continue; }
            if (bin_out && fresh_file) fo.write(CLPBIN_MAGIC, 8);
            rng_state = seed * 0x9E3779B97F4A7C15ULL + 7;
            Engine eng;
            eng.set_hash_mb(16);
            uint64_t written = 0;
            for (int g = 0; g < games; ++g) {
                Position p;
                p.set_startpos();
                eng.clear_hash();
                std::unordered_map<uint64_t, int> counts;
                counts[p.key] = 1;
                struct Rec { std::string lppn; int score; int stm; int ply; Move best; };
                std::vector<Rec> recs;
                int result_cam = 0;  // +1 CAM wins, -1 XANH wins, 0 draw
                bool discard = false;
                int adj_sign = 0, adj_run = 0;
                for (int ply = 0; ply < 400; ++ply) {
                    MoveList ml;
                    p.gen_legal(ml);
                    if (ml.n == 0) { result_cam = p.stm == CAM ? -1 : 1; break; }
                    {   // Dieu 5: every legal move creates a 3rd occurrence -> draw
                        bool all_rep = true;
                        Undo ur;
                        for (int i = 0; i < ml.n && all_rep; ++i) {
                            p.make(ml.m[i], ur);
                            const auto it = counts.find(p.key);
                            if (it == counts.end() || it->second < 2) all_rep = false;
                            p.unmake(ur);
                        }
                        if (all_rep) { result_cam = 0; break; }
                    }
                    Move m;
                    int score = 0;
                    if (ply < random_plies + 4) {  // 4 prelude drops + random opening plies
                        m = ml.m[rnd() % uint64_t(ml.n)];
                        // board moves are far fewer than drops: re-draw a drop a few times so stacks and captures appear
                        for (int tries = 0; tries < 3 && mv_kind(m) == MK_DROP && !p.reserve_pending(p.stm); ++tries)
                            m = ml.m[rnd() % uint64_t(ml.n)];
                    } else {
                        eng.root = p;
                        eng.game_counts = counts;
                        Limits lim;
                        lim.nodes = nodes;
                        eng.new_search();
                        m = eng.think(lim, nullptr, &score);
                        if (m == MOVE_NONE) { result_cam = p.stm == CAM ? -1 : 1; break; }
                        if (open_limit > 0 && ply == random_plies + 4 && std::abs(score) > open_limit) { discard = true; break; }
                        const int dst = mv_dst(m), kind = mv_kind(m);
                        const bool is_cap = (kind == MK_SINGLE || kind == MK_TEAM) && p.h[dst] && pc(p.top(dst)) != p.stm;
                        if (std::abs(score) < VALUE_MATE_BOUND && !p.in_check(p.stm) && !(skip_caps && is_cap))
                            recs.push_back({p.lppn(), score, p.stm, ply, m});
                        if (std::abs(score) >= VALUE_MATE_BOUND) {  // adjudicate forced mates
                            result_cam = (score > 0) == (p.stm == CAM) ? 1 : -1;
                            break;
                        }
                        if (adj > 0) {  // lopsided for 4 searched plies in a row: adjudicate the win
                            const int sign = std::abs(score) >= adj ? ((score > 0) == (p.stm == CAM) ? 1 : -1) : 0;
                            adj_run = sign != 0 && sign == adj_sign ? adj_run + 1 : (sign != 0 ? 1 : 0);
                            adj_sign = sign;
                            if (adj_run >= 4) { result_cam = sign; break; }
                        }
                    }
                    Undo u;
                    const int mover = p.stm;
                    p.make(m, u);
                    if (++counts[p.key] >= 3) {  // Dieu 4: the mover loses
                        result_cam = mover == CAM ? -1 : 1;
                        break;
                    }
                }
                if (discard) continue;
                for (const Rec& r : recs) {
                    const int res = r.stm == CAM ? result_cam : -result_cam;
                    if (bin_out) {
                        Position rp;
                        rp.set_lppn(r.lppn);
                        DataRec dr;
                        dr.score = r.score; dr.result = res; dr.ply = r.ply; dr.best = r.best;
                        std::string rec;
                        pack_record(rp, dr, rec);
                        fo.write(rec.data(), std::streamsize(rec.size()));
                    } else {
                        // lppn|score|result|ply|best move (move_tuple); readers must accept 3 or 5 fields
                        fo << r.lppn << '|' << r.score << '|' << res << '|' << r.ply << '|' << move_tuple(r.best) << '\n';
                    }
                    ++written;
                }
                fo.flush();
            }
            fo.close();
            std::cout << "gensfen done games=" << games << " positions=" << written << std::endl;
        } else if (cmd == "randpos" || cmd == "selfcheck" || cmd == "mate1check") {
            // mate1check: only the has_evasion / mate1ply brute-force comparison
            int n = 100, maxply = 200;
            uint64_t seed = 1;
            is >> n >> seed >> maxply;
            maxply = std::max(1, maxply);  // rnd() % maxply below (F-04)
            if (!random_walk(n, seed, maxply, cmd == "randpos", cmd != "randpos", cmd == "mate1check")) exit_code = 1;
            if (cmd == "randpos") std::cout << "end" << std::endl;
        } else if (cmd == "pack" || cmd == "unpack" || cmd == "bincheck") {
            // pack <in.txt> <out.bin> [dedupe] : "lppn|score|result[|ply|move]" lines -> clpbin1 (see binfmt.h)
            // unpack <in.bin> <out.txt>        : clpbin1 -> "lppn|score|result|ply|move" lines
            // bincheck <in.txt>                : pack + unpack in memory, every record must round-trip
            std::string in, out, opt;
            is >> in;
            if (cmd != "bincheck") is >> out >> opt;
            if (cmd == "unpack") {
                std::ifstream fi(in, std::ios::binary);
                std::string data((std::istreambuf_iterator<char>(fi)), std::istreambuf_iterator<char>());
                std::ofstream fo(out, std::ios::binary);
                if (!fi || !fo || data.compare(0, 8, CLPBIN_MAGIC) != 0) { std::cout << "error cannot read clpbin" << std::endl; continue; }
                const char* cur = data.data() + 8;
                const char* end = data.data() + data.size();
                uint64_t n = 0;
                Position q;
                DataRec r;
                while (cur < end) {
                    if (!unpack_record(cur, end, q, r)) { std::cout << "error bad record after " << n << std::endl; exit_code = 1; break; }
                    fo << q.lppn() << '|' << r.score << '|' << r.result << '|' << r.ply << '|'
                       << (r.best == MOVE_NONE ? std::string("none") : move_tuple(r.best)) << '\n';
                    ++n;
                }
                std::cout << "unpack records " << n << std::endl;
                continue;
            }
            std::ifstream fi(in, std::ios::binary);
            if (!fi) { std::cout << "error cannot open " << in << std::endl; continue; }
            std::string blob = CLPBIN_MAGIC, l;
            std::unordered_map<uint64_t, int> seen;
            uint64_t n = 0, skipped = 0, dups = 0, nomove = 0;
            while (std::getline(fi, l)) {
                while (!l.empty() && (l.back() == '\n' || l.back() == '\r')) l.pop_back();
                std::vector<std::string> f;
                for (size_t a = 0;;) {
                    const size_t b2 = l.find('|', a);
                    f.push_back(l.substr(a, b2 == std::string::npos ? std::string::npos : b2 - a));
                    if (b2 == std::string::npos) break;
                    a = b2 + 1;
                }
                Position q;
                if (f.size() < 3 || !q.set_lppn(f[0])) { ++skipped; continue; }
                if (opt == "dedupe" && !seen.emplace(q.key, 1).second) { ++dups; continue; }
                DataRec r;
                r.score = std::atoi(f[1].c_str());
                r.result = std::atoi(f[2].c_str());
                if (f.size() >= 4) r.ply = std::atoi(f[3].c_str()); else r.ply = q.ply;
                if (f.size() >= 5 && f[4] != "none") {
                    r.best = find_tuple(q, f[4]);
                    if (r.best == MOVE_NONE) ++nomove;
                }
                if (cmd == "bincheck") {
                    std::string one;
                    pack_record(q, r, one);
                    const char* cur = one.data();
                    Position q2;
                    DataRec r2;
                    if (!unpack_record(cur, one.data() + one.size(), q2, r2) || cur != one.data() + one.size() || q2.lppn() != q.lppn() ||
                        q2.key != q.key || r2.score != std::clamp(r.score, -32000, 32000) || r2.result != std::clamp(r.result, -1, 1) ||
                        r2.ply != r.ply || r2.best != r.best) {
                        std::cout << "FAIL bincheck at " << l.substr(0, 80) << std::endl;
                        exit_code = 1;
                        break;
                    }
                } else {
                    pack_record(q, r, blob);
                }
                ++n;
            }
            if (cmd == "pack") {
                std::ofstream fo(out, std::ios::binary);
                fo.write(blob.data(), std::streamsize(blob.size()));
            }
            std::cout << cmd << " records " << n << " skipped " << skipped << " dups " << dups << " move_not_found " << nomove << std::endl;
        } else if (cmd == "eval") {
            std::cout << "eval " << evaluate(pos);
            if (const nnue::Network* net = nnue::loaded()) {
                const int nn = nnue::evaluate_full(*net, pos);
                std::cout << " nnue " << nn;
                if (net->residual) std::cout << " final " << nnue::final_eval(*net, pos, nn);
            }
            std::cout << std::endl;
        } else if (cmd == "evalfile") {
            // evalfile <path>: load a network (invalid -> no network, HCE)
            std::string path, err;
            is >> path;
            if (nnue::load(path, &err)) std::cout << "nnue loaded " << path << std::endl;
            else std::cout << "nnue not loaded (" << err << "), using HCE" << std::endl;
        } else if (cmd == "usennue") {
            int on = 1;
            is >> on;
            nnue::set_use(on != 0);
            std::cout << "usennue " << (nnue::active() ? 1 : 0) << std::endl;
        } else if (cmd == "nnuerandom") {
            // nnuerandom <out.nn> <seed> [residual]: random small-weight network in the spec format (tests only);
            // "residual" writes a KJNNUE2 (HCE + network) file
            std::string out, kind;
            uint64_t seed = 1;
            is >> out >> seed >> kind;
            std::unique_ptr<nnue::Network> net(new nnue::Network);
            net->residual = kind == "residual";
            nnue::randomize(*net, seed);
            std::string err;
            std::unique_ptr<nnue::Network> back(new nnue::Network);
            const bool ok = nnue::save_file(out, *net) && nnue::load_file(out, *back, &err) && nnue::same(*net, *back);
            std::cout << "nnuerandom " << out << (ok ? std::string(" ok") : " FAIL " + err) << std::endl;
            if (!ok) exit_code = 1;
        } else if (cmd == "nnuedump") {
            // nnuedump <out> [--v1] <in1.txt|dir> [in2 ...]: KJFEAT2 training records (spec 8b: score, static HCE,
            // result, features); --v1 writes KJFEAT1 (spec 6, no HCE field)
            std::string out;
            is >> out;
            std::vector<std::string> args;
            bool v1 = false;
            for (std::string a; is >> a;) {
                if (a == "--v1") v1 = true;
                else args.push_back(a);
            }
            const auto files = expand_inputs(args);
            std::ofstream fo(out, std::ios::binary);
            if (!fo || files.empty()) { std::cout << "error cannot open output or no input" << std::endl; continue; }
            fo.write(v1 ? "KJFEAT1\n" : "KJFEAT2\n", 8);
            auto t0 = std::chrono::steady_clock::now();
            LabelStats st;
            std::string buf;
            uint64_t feats = 0, hce_clamped = 0;
            int max_n = 0;
            read_labelled(files, st, [&](const Position& p, int score, int result) {
                uint16_t us[nnue::MAX_ACTIVE + 8], them[nnue::MAX_ACTIVE + 8];
                const int n = nnue::features(p, p.stm, us);
                const int n2 = nnue::features(p, other(p.stm), them);
                if (n != n2 || n > 255) { std::cout << "FAIL feature count " << n << " " << n2 << std::endl; exit_code = 1; return false; }
                const int16_t sc = int16_t(std::clamp(score, -10000, 10000));
                const int8_t rs = int8_t(result);
                const uint8_t nn = uint8_t(n);
                buf.append(reinterpret_cast<const char*>(&sc), 2);
                if (!v1) {
                    const int16_t hce = int16_t(std::clamp(evaluate(p), -10000, 10000));
                    if (hce == 10000 || hce == -10000) ++hce_clamped;
                    buf.append(reinterpret_cast<const char*>(&hce), 2);
                }
                buf.append(reinterpret_cast<const char*>(&rs), 1);
                buf.append(reinterpret_cast<const char*>(&nn), 1);
                buf.append(reinterpret_cast<const char*>(us), 2 * size_t(n));
                buf.append(reinterpret_cast<const char*>(them), 2 * size_t(n));
                feats += uint64_t(n);
                max_n = std::max(max_n, n);
                if (buf.size() >= (1u << 22)) { fo.write(buf.data(), std::streamsize(buf.size())); buf.clear(); }
                return true;
            });
            fo.write(buf.data(), std::streamsize(buf.size()));
            fo.close();
            const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            std::error_code ec;
            const auto bytes = std::filesystem::file_size(out, ec);
            std::cout << "nnuedump files " << st.files << " missing " << st.missing << " lines " << st.lines << " records " << st.ok
                      << " dups " << st.dups << " big_score " << st.big << " bad " << st.bad << " avg_features "
                      << (st.ok ? double(feats) / double(st.ok) : 0.0) << " max_features " << max_n << " bytes "
                      << (ec ? 0 : uint64_t(bytes)) << " format " << (v1 ? "KJFEAT1" : "KJFEAT2") << " hce_clamped " << hce_clamped
                      << " sec " << secs << std::endl;
        } else if (cmd == "nnueeval") {
            // nnueeval <net.nn> <in.txt> <n>: eval_cp (side to move) of the first n records, one per line (spec 7),
            // then one summary line "nnueeval done ..."
            std::string netf, in;
            int n = 10;
            is >> netf >> in >> n;
            std::unique_ptr<nnue::Network> net(new nnue::Network);
            std::string err;
            if (!nnue::load_file(netf, *net, &err)) { std::cout << "error " << err << std::endl; continue; }
            LabelStats st;
            int printed = 0, mism = 0;
            std::string outbuf;
            if (n > 0)
                read_labelled(expand_inputs({in}), st, [&](const Position& p, int, int) {
                    const int nn = nnue::evaluate_full(*net, p);
                    if (nn != nnue::evaluate_full(*net, p, true)) ++mism;
                    // plain net: eval_cp; residual net (KJNNUE2): HCE + eval_cp clamped to +-28999 (spec 8b)
                    const int v = net->residual ? nnue::final_eval(*net, p, nn) : nn;
                    outbuf += std::to_string(v);
                    outbuf += '\n';
                    return ++printed < n;
                });
            std::cout << outbuf << "nnueeval done n " << printed << " scalar_mismatches " << mism << std::endl;
            if (mism) exit_code = 1;
        } else if (cmd == "nnuesearchcheck") {
            // nnuesearchcheck <ms> [plies] [net.nn]: real searches (1 and 4 threads) with g_nncheck on: every eval_at()
            // is compared with a full refresh, accumulators with refresh_acc, side to move with the ply parity (null
            // moves included) and the key with compute_key. Positions: startpos, the bench positions, positions of a
            // short self-play game (`plies` moves, default 16) played by the checked search itself.
            int ms = 300, plies = 16;
            std::string netf;
            is >> ms >> plies >> netf;
            if (!netf.empty() && netf != "residual") {
                std::string err;
                if (!nnue::load(netf, &err)) { std::cout << "error " << err << std::endl; continue; }
            } else if (!nnue::loaded() || netf == "residual") {
                std::unique_ptr<nnue::Network> r(new nnue::Network);
                r->residual = netf == "residual";
                nnue::randomize(*r, 1);
                const std::string nm = r->residual ? "random-residual" : "random";
                nnue::install(std::move(r), nm);
            }
            nnue::set_use(true);
            std::cout << "nnuesearchcheck net " << nnue::loaded_name() << std::endl;
            std::vector<std::string> P = {
                "lppn1 X2K2S2T2V2T2S2K2X2/1L22P24/B2B2B2B2B2B2B2B2B2/9/9/9/b0b0b0b0b0b0b0b0b0/3p02l02/x0k0s0t0v0t0s0k0x0 c -/- -/- 4",
                "lppn1 1B2B26/2S2S2V21T21P2/2B2B2B2B21B21/6b02/3B21P23/9/L24b0b0b0b0/3t0x11B11x0/8v0 x -/- TKKXBBB/TSSKKXLB 119",
                "lppn1 2S2T21x21K3X2/2P2V21t33/2B2B2B21B2B2B2/2B22S21P21/1B27/1l02b04/K11b0b0b0b01b0b0/2T12v03/3B11s12x0 c -/- TKB/SKXLB 94",
            };
            g_nncheck.reset();
            g_nncheck.on = true;
            int legal_bad = 0;
            for (int threads : {1, 4}) {
                Engine eng;
                eng.set_threads(threads);
                Limits lim;
                lim.movetime = ms;
                auto think_at = [&](const Position& p, const std::unordered_map<uint64_t, int>& counts) {
                    eng.root = p;
                    eng.game_counts = counts;
                    eng.new_search();
                    int sc = 0;
                    const Move m = eng.think(lim, nullptr, &sc);
                    MoveList ml;
                    Position q = p;
                    q.gen_legal(ml);
                    bool ok = m == MOVE_NONE ? ml.n == 0 : false;
                    for (int i = 0; i < ml.n; ++i) ok |= ml.m[i] == m;
                    if (!ok) ++legal_bad;
                    return std::make_pair(m, sc);
                };
                for (const std::string& l : P) {
                    Position p;
                    p.set_lppn(l);
                    eng.clear_hash();
                    std::unordered_map<uint64_t, int> c{{p.key, 1}};
                    const auto r = think_at(p, c);
                    std::cout << "  threads " << threads << " score " << r.second << " best " << move_tuple(r.first) << std::endl;
                }
                // a short game: TT reuse between moves, repetition counts, reserve drops, both sides to move
                Position g;
                g.set_startpos();
                eng.clear_hash();
                std::unordered_map<uint64_t, int> counts{{g.key, 1}};
                for (int i = 0; i < plies; ++i) {
                    const auto r = think_at(g, counts);
                    if (r.first == MOVE_NONE) break;
                    Undo u;
                    g.make(r.first, u);
                    if (++counts[g.key] >= 3) break;
                }
                std::cout << "  threads " << threads << " game reached " << g.lppn() << std::endl;
            }
            g_nncheck.on = false;
            const NnueSearchCheck& c = g_nncheck;
            const uint64_t bad =
                c.eval_mismatch + c.acc_mismatch + c.stm_mismatch + c.key_mismatch + c.net_mismatch + c.final_mismatch + uint64_t(legal_bad);
            std::cout << "nnuesearchcheck evals " << c.evals << " helper_evals " << c.helper_evals << " qsearch_evals " << c.qs_evals
                      << " evals_below_null " << c.after_null << " eval_mismatch " << c.eval_mismatch << " acc_mismatch " << c.acc_mismatch
                      << " stm_mismatch " << c.stm_mismatch << " key_mismatch " << c.key_mismatch << " net_mismatch " << c.net_mismatch
                      << " final_mismatch " << c.final_mismatch << " residual_evals " << c.residual_evals << " illegal_best " << legal_bad << " mate_range_raw " << c.clamp_hits << (bad ? " FAIL" : " OK") << std::endl;
            if (bad) exit_code = 1;
        } else if (cmd == "nnuecheck") {
            // nnuecheck [nodes] [seed] [maxply] [net.nn|residual]: random walks with make / unmake / null moves; the
            // lazily updated accumulator stack must equal a full refresh, and AVX2 == scalar evaluation (spec 8); the
            // final value must equal HCE evaluate() + output for a residual net. Network: the given file, else the
            // loaded one, else a random one ("residual": a random KJNNUE2 one).
            int n = 100000, maxply = 120;
            uint64_t seed = 1;
            std::string netf;
            is >> n >> seed >> maxply >> netf;
            maxply = std::clamp(maxply, 1, MAX_PLY - 2);
            std::unique_ptr<nnue::Network> own;
            const nnue::Network* net = nnue::loaded();
            if (!netf.empty() && netf != "residual") {
                own.reset(new nnue::Network);
                std::string err;
                if (!nnue::load_file(netf, *own, &err)) { std::cout << "error " << err << std::endl; continue; }
                net = own.get();
            } else if (!net || netf == "residual") {
                own.reset(new nnue::Network);
                own->residual = netf == "residual";
                nnue::randomize(*own, seed);
                net = own.get();
            }
            rng_state = seed * 0x9E3779B97F4A7C15ULL + 1;
            std::unique_ptr<nnue::AccStack> st(new nnue::AccStack);
            uint64_t nodes = 0, bad = 0, nulls = 0, unmakes = 0, nonzero = 0;
            alignas(64) int16_t ref[2][nnue::FT_OUT];
            auto verify = [&](Position& q, int ply, const char* what) {
                nnue::refresh_acc(*net, q, CAM, ref[CAM]);
                nnue::refresh_acc(*net, q, XANH, ref[XANH]);
                bool ok = std::memcmp(st->acc(ply, *net, CAM), ref[CAM], sizeof ref[CAM]) == 0 &&
                          std::memcmp(st->acc(ply, *net, XANH), ref[XANH], sizeof ref[XANH]) == 0;
                const int v = st->evaluate(ply, *net, q);
                ok = ok && v == nnue::evaluate_full(*net, q, true) && v == st->evaluate(ply, *net, q, true);
                const int fin = nnue::final_eval(*net, q, v);
                ok = ok && fin == std::clamp(net->residual ? evaluate(q) + v : v, -(VALUE_MATE_BOUND - 1), VALUE_MATE_BOUND - 1);
                nonzero += v != 0;
                ++nodes;
                if (!ok && ++bad <= 3) std::cout << "NNUEMISMATCH " << what << " ply " << ply << " " << q.lppn() << std::endl;
                return ok;
            };
            Position q;
            struct Step { Move m; Undo u; bool null; };
            std::vector<Step> path;
            while (nodes < uint64_t(n) && bad == 0) {
                q.set_startpos();
                st->refresh(0, *net, q);
                path.clear();
                const int len = 1 + int(rnd() % uint64_t(maxply));
                for (int i = 0; i < len && bad == 0; ++i) {
                    const int ply = int(path.size());
                    if (rnd() % 16 == 0 && !q.in_check(q.stm) && !q.reserve_pending(q.stm)) {
                        q.do_null();
                        st->push_null(ply + 1);
                        path.push_back({MOVE_NONE, Undo(), true});
                        ++nulls;
                    } else {
                        MoveList ml;
                        q.gen_legal(ml);
                        if (ml.n == 0) break;
                        Move m = ml.m[rnd() % uint64_t(ml.n)];
                        for (int tries = 0; tries < 3 && mv_kind(m) == MK_DROP && !q.reserve_pending(q.stm); ++tries)
                            m = ml.m[rnd() % uint64_t(ml.n)];
                        path.push_back({m, Undo(), false});
                        MoveDelta d;
                        q.make(m, path.back().u, &d);
                        st->push(ply + 1, d, q);
                    }
                    // verify only sometimes, so several pending differences are applied in one lazy chain
                    if (rnd() % 3 == 0 && !verify(q, int(path.size()), "after make")) break;
                    if (rnd() % 4 == 0 && path.size() > 1) {  // back up 1..3 plies, verify, keep walking from there
                        const int back = 1 + int(rnd() % 3);
                        for (int k = 0; k < back && path.size() > 1; ++k) {
                            if (path.back().null) q.undo_null();
                            else q.unmake(path.back().u);
                            path.pop_back();
                            ++unmakes;
                        }
                        if (!verify(q, int(path.size()), "after unmake")) break;
                    }
                }
            }
            std::cout << "nnuecheck " << (net->residual ? "residual" : "plain") << " nodes=" << nodes << " nulls=" << nulls << " unmakes=" << unmakes << " nonzero_evals=" << nonzero
                      << " mismatches=" << bad << std::endl;
            if (bad) exit_code = 1;
        } else if (cmd == "dfpncheck") {
            // dfpncheck <n> <seed> <maxply> <brute_depth>: random positions (side to move not in check); a brute-force
            // AND/OR mate search (attacker moves <= brute_depth) must be matched by df-pn, and every df-pn proof is
            // re-verified by brute force with a deeper bound (soundness).
            int n = 500, maxply = 120, bd = 3;
            uint64_t seed = 1;
            std::string file;
            is >> n >> seed >> maxply >> bd >> file;
            maxply = std::clamp(maxply, 1, MAX_PLY);
            std::vector<std::string> from_file;  // optional: positions "lppn|..." of this file, ones with |score| >= 400 first
            if (!file.empty()) {
                std::ifstream fi(file);
                for (std::string l; std::getline(fi, l);) {
                    const size_t a1 = l.find('|'), b1 = a1 == std::string::npos ? a1 : l.find('|', a1 + 1);
                    if (b1 == std::string::npos) continue;
                    if (std::abs(std::atoi(l.substr(a1 + 1, b1 - a1 - 1).c_str())) >= 400) from_file.push_back(l.substr(0, a1));
                }
            }
            size_t ff = 0;
            rng_state = seed * 0x9E3779B97F4A7C15ULL + 1;
            Engine eng;
            eng.set_hash_mb(4);
            struct Brute {
                uint64_t budget = 0;
                bool or_node(Position& p, int d) {
                    const int us = p.stm;
                    MoveList ml;
                    p.gen_legal(ml);
                    Undo u;
                    for (int i = 0; i < ml.n; ++i) {
                        if (!p.may_give_check(ml.m[i])) continue;
                        if (budget == 0) return false;
                        --budget;
                        p.make(ml.m[i], u);
                        bool mate = false;
                        if (p.in_check(p.stm)) {
                            MoveList ev;
                            p.gen_legal(ev);
                            if (ev.n == 0) mate = true;
                            else if (d > 1) {
                                mate = true;
                                Undo u2;
                                for (int j = 0; j < ev.n && mate; ++j) {
                                    p.make(ev.m[j], u2);
                                    mate = or_node(p, d - 1);
                                    p.unmake(u2);
                                }
                            }
                        }
                        p.unmake(u);
                        (void)us;
                        if (mate) return true;
                    }
                    return false;
                }
            };
            int checked = 0, brute_mates = 0, dfpn_found = 0, missed = 0, unsound = 0;
            while (checked < n) {
                Position p;
                if (!file.empty()) {
                    if (ff >= from_file.size()) break;
                    if (!p.set_lppn(from_file[ff++])) continue;
                } else {
                    p.set_startpos();
                    const int len = 8 + int(rnd() % uint64_t(maxply));
                    for (int i = 0; i < len; ++i) {
                        MoveList ml;
                        p.gen_legal(ml);
                        if (ml.n == 0) break;
                        Undo u;
                        p.make(ml.m[rnd() % uint64_t(ml.n)], u);
                    }
                }
                if (p.in_check(p.stm) || p.reserve_pending(p.stm)) continue;
                ++checked;
                Position q = p;
                Brute b1;
                b1.budget = 300000;
                const bool bm = b1.or_node(q, bd);
                brute_mates += bm;
                eng.root = p;
                eng.game_counts.clear();
                eng.game_counts[p.key] = 1;
                const Move m = eng.dfpn_probe(p, 400000, 2000);
                if (m != MOVE_NONE) {
                    ++dfpn_found;
                    // soundness: after the proof move every defence must lose to a mate of <= bd + 3 attacker moves
                    Position r = p;
                    Undo u;
                    r.make(m, u);
                    bool ok = true;
                    MoveList ev;
                    r.gen_legal(ev);
                    Brute b2;
                    b2.budget = 3000000;
                    for (int j = 0; j < ev.n && ok; ++j) {
                        Undo u2;
                        r.make(ev.m[j], u2);
                        ok = b2.or_node(r, bd + 3);
                        r.unmake(u2);
                    }
                    if (!ok && b2.budget > 0) { ++unsound; std::cout << "UNSOUND " << p.lppn() << " " << move_tuple(m) << std::endl; }
                } else if (bm) {
                    ++missed;
                    std::cout << "MISSED " << p.lppn() << std::endl;
                }
            }
            std::cout << "dfpncheck positions=" << checked << " brute_mates=" << brute_mates << " dfpn_found=" << dfpn_found
                      << " missed=" << missed << " unsound=" << unsound << std::endl;
            if (unsound) exit_code = 1;
        } else if (cmd == "acccheck") {
            // acccheck <n> <seed> <maxply>: random walks with push/pop; the incremental evaluator must equal
            // eval_features / evaluate() after every move, every undo and after a 3-deep make/unmake (P6 test)
            int n = 300, maxply = 120;
            uint64_t seed = 1;
            is >> n >> seed >> maxply;
            maxply = std::clamp(maxply, 1, MAX_PLY);  // the accumulator stack holds MAX_PLY + 16 entries
            rng_state = seed * 0x9E3779B97F4A7C15ULL + 1;
            uint64_t nodes = 0, bad = 0;
            auto verify = [&](Position& q, const EvalAcc& acc, const char* what) {
                int f1[EVAL_NW], f2[EVAL_NW];
                eval_features(q, f1);
                acc.features(q, f2);
                bool ok = acc.value(q) == evaluate(q);
                for (int i = 0; i < EVAL_NW && ok; ++i) ok = f1[i] == f2[i];
                ++nodes;
                if (!ok && ++bad <= 3) std::cout << "ACCMISMATCH " << what << " " << q.lppn() << std::endl;
                return ok;
            };
            Position q;
            EvalAcc acc;
            while (nodes < uint64_t(n) * 4 && bad == 0) {
                q.set_startpos();
                acc.refresh(q);
                const int len = 1 + int(rnd() % uint64_t(maxply));
                for (int i = 0; i < len; ++i) {
                    MoveList ml;
                    q.gen_legal(ml);
                    if (ml.n == 0) break;
                    const Move m = ml.m[rnd() % uint64_t(ml.n)];
                    Undo u;
                    MoveDelta d;
                    q.make(m, u, &d);
                    acc.push(d, q);
                    if (!verify(q, acc, "after make")) break;
                    if (rnd() % 3 == 0) {  // undo and verify the restored state, then redo
                        q.unmake(u);
                        acc.pop();
                        if (!verify(q, acc, "after unmake")) break;
                        q.make(m, u, &d);
                        acc.push(d, q);
                    }
                }
            }
            std::cout << "acccheck nodes=" << nodes << " mismatches=" << bad << std::endl;
            if (bad) exit_code = 1;
        } else if (cmd == "evalsym") {
            // evalsym <n> <seed> <maxply>: evaluate(pos) must equal evaluate(left-right mirror) (P4 test)
            int n = 200, maxply = 120;
            uint64_t seed = 1;
            is >> n >> seed >> maxply;
            maxply = std::max(1, maxply);
            rng_state = seed * 0x9E3779B97F4A7C15ULL + 1;
            int checked = 0, bad = 0;
            while (checked < n) {
                Position p;
                p.set_startpos();
                const int len = 1 + int(rnd() % uint64_t(maxply));
                for (int i = 0; i < len; ++i) {
                    MoveList ml;
                    p.gen_legal(ml);
                    if (ml.n == 0) break;
                    Undo u;
                    p.make(ml.m[rnd() % uint64_t(ml.n)], u);
                }
                Position m;
                if (!m.set_lppn(mirror_lppn(p))) { std::cout << "FAIL mirror lppn rejected" << std::endl; exit_code = 1; break; }
                ++checked;
                if (evaluate(p) != evaluate(m)) {
                    if (++bad <= 3) std::cout << "ASYM " << p.lppn() << " " << evaluate(p) << " vs " << evaluate(m) << std::endl;
                }
            }
            std::cout << "evalsym checked=" << checked << " asymmetric=" << bad << std::endl;
            if (bad) exit_code = 1;
        } else if (cmd == "evalbench") {
            // evalbench [iterations]: ns per evaluate() / gen_legal() / attacked-based in_check on the current position
            int iters = 200000;
            is >> iters;
            iters = std::max(1, iters);
            auto t0 = std::chrono::steady_clock::now();
            int64_t sink = 0;
            for (int i = 0; i < iters; ++i) sink += evaluate(pos);
            const double ev = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / iters;
            if (const nnue::Network* net = nnue::loaded()) {
                // NNUE: full refresh + forward, forward only (AVX2), forward only on the scalar reference path
                t0 = std::chrono::steady_clock::now();
                for (int i = 0; i < iters; ++i) sink += nnue::evaluate_full(*net, pos);
                const double full = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / iters;
                alignas(64) int16_t a[2][nnue::FT_OUT];
                nnue::refresh_acc(*net, pos, CAM, a[CAM]);
                nnue::refresh_acc(*net, pos, XANH, a[XANH]);
                t0 = std::chrono::steady_clock::now();
                for (int i = 0; i < iters; ++i) {
                    a[0][i & 255] = int16_t(a[0][i & 255] ^ int16_t(sink & 1));  // defeat hoisting
                    sink += nnue::forward(*net, a[pos.stm], a[other(pos.stm)]);
                }
                const double fwd = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / iters;
                t0 = std::chrono::steady_clock::now();
                for (int i = 0; i < iters / 10; ++i) sink += nnue::forward(*net, a[pos.stm], a[other(pos.stm)], true);
                const double fws = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / (iters / 10 + 1e-9);
                uint16_t f[nnue::MAX_ACTIVE + 8];
                t0 = std::chrono::steady_clock::now();
                for (int i = 0; i < iters; ++i) sink += nnue::final_eval(*net, pos, int(sink & 1));
                const double fin = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / iters;
                std::cout << "evalbench final_eval_ns " << fin << (net->residual ? " (residual: HCE + net)" : " (plain)") << std::endl;
                std::cout << "evalbench nnue_full_ns " << full << " nnue_forward_ns " << fwd << " nnue_forward_scalar_ns " << fws
                          << " features " << nnue::features(pos, CAM, f) << std::endl;
            }
            t0 = std::chrono::steady_clock::now();
            MoveList ml;
            for (int i = 0; i < iters / 10; ++i) { pos.gen_legal(ml); sink += ml.n; }
            const double gl = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / (iters / 10 + 1e-9);
            std::cout << "evalbench eval_ns " << ev << " gen_legal_ns " << gl << " moves " << ml.n << " (" << (sink & 1) << ")" << std::endl;
        } else if (cmd == "mate1") {
            // mate1 [iterations]: mate-in-one on the current position, with time per call
            int iters = 100000;
            is >> iters;
            if (pos.in_check(pos.stm)) { std::cout << "error in check" << std::endl; continue; }
            Move m = pos.mate1ply();
            auto t0 = std::chrono::steady_clock::now();
            uint64_t sink = 0;
            for (int i = 0; i < iters; ++i) sink += pos.mate1ply();
            double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
            std::cout << "mate1 " << (m == MOVE_NONE ? std::string("none") : move_tuple(m)) << " us_per_call "
                      << us / std::max(1, iters) << " (" << (sink & 1) << ")" << std::endl;
        } else {
            std::cout << "error unknown command" << std::endl;
        }
    }
    return exit_code;
}
