// Kijin - Co Long Phuong engine. GPL-3.0.
// clp-ep 1 protocol (handshake "clp 1"), see ref/CLP_ep1.md and ref/gui/engine/client.py.
#include <cstdint>
#include <iostream>
#include <mutex>
#include <new>
#include <unordered_map>
#include <sstream>
#include <string>
#include <thread>

#include "json.h"
#include "search.h"

namespace kijin {

namespace {

std::mutex out_mu;
void emit(const std::string& line) {
    std::lock_guard<std::mutex> lk(out_mu);
    std::cout << line << "\n" << std::flush;
}

Json sq_json(int s) {
    if (s == NO_SQ) return Json::null();
    Json a = Json::array();
    a.push(Json::integer(s / 9)).push(Json::integer(s % 9));
    return a;
}

Json move_json(Move m) {
    const int k = mv_kind(m);
    static const char* KIND[4] = {"single", "team", "rotate", "drop"};
    Json j = Json::object();
    j.set("schema", Json::string("clp.move/1"));
    j.set("kind", Json::string(KIND[k]));
    j.set("src", k == MK_DROP ? Json::null() : sq_json(mv_src(m)));
    j.set("dst", k == MK_ROTATE ? Json::null() : sq_json(mv_dst(m)));
    j.set("ptype", Json::string(PTYPE_NAME[mv_ptype(m)]));
    j.set("facing", k == MK_DROP ? Json::integer(mv_facing(m)) : Json::null());
    j.set("rotate_after", Json::integer(mv_rot(m)));
    j.set("notation", Json::null());
    return j;
}

struct Option {
    const char* name;
    int def, lo, hi;
};
const Option OPTIONS[] = {
    {"Threads", 1, 1, 32}, {"Hash", 64, 1, 2048}, {"MultiPV", 1, 1, 1},
    {"Depth", 100, 1, 100}, {"MoveOverhead", 15, 0, 1000}, {"OwnBook", 0, 0, 1}, {"DfpnPct", 0, 0, 100},  // no opening book yet
};

// Whole-string integer parse (K-15): "abc", "12x" and "" are rejected instead of read as 0 / 12.
bool parse_int(const std::string& s, int& out) {
    size_t b = s.find_first_not_of(" \t");
    size_t e = s.find_last_not_of(" \t");
    if (b == std::string::npos) return false;
    try {
        size_t used = 0;
        const long v = std::stol(s.substr(b, e - b + 1), &used);
        if (used != e - b + 1 || v < INT32_MIN || v > INT32_MAX) return false;
        out = int(v);
    } catch (...) {
        return false;
    }
    return true;
}

class Protocol {
public:
    void run() {
        emit(std::string("id name Kijin ") + KIJIN_VERSION);
        emit("id author Kijin authors");
        emit("protocol clp-ep 1");
        emit("capability search legal");
        emit("capability clocks movetime");
        emit("capability search infinite");
        emit("capability control stop");
        for (const Option& o : OPTIONS)
            emit(std::string("option name ") + o.name + " type spin default " + std::to_string(o.def) + " min " +
                 std::to_string(o.lo) + " max " + std::to_string(o.hi));
        nnue::load_default_once();
        emit("option name UseNNUE type spin default 1 min 0 max 1");
        emit("option name EvalFile type string default kijin.nn");
        // a single informational line during the handshake (GUI / referee ignore unknown handshake lines)
        emit(nnue::loaded() ? "info string NNUE " + nnue::loaded_name() : std::string("info string NNUE off: no valid kijin.nn, using HCE"));
        emit("clpok");
        std::string line;
        while (std::getline(std::cin, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            std::istringstream is(line);
            std::string cmd;
            is >> cmd;
            if (cmd.empty()) continue;
            if (cmd == "quit") break;
            // isready is answered at once, also while a search runs (F-02): commands are handled
            // in order on this thread, so everything sent before is already processed
            if (cmd == "isready") emit("readyok");
            else if (cmd == "newgame") { eng_.stop = true; wait_search(); eng_.clear_hash(); emit("newgameok"); }
            else if (cmd == "setoption") { eng_.stop = true; wait_search(); setoption(line); }
            else if (cmd == "position") { eng_.stop = true; wait_search(); position(is); }
            else if (cmd == "histsize") emit("histsize " + std::to_string(eng_.game_counts.size()));  // test hook (K-03)
            else if (cmd == "go") go(is);
            else if (cmd == "stop") { eng_.stop = true; wait_search(); }
            else emit("error id 0 code UNKNOWN_COMMAND message64 " + b64url_encode("{\"message\":\"unknown command\"}"));
        }
        eng_.stop = true;
        wait_search();
    }

private:
    Engine eng_;
    std::thread worker_;
    bool have_state_ = false;
    Json result_;  // root result object from the state
    int depth_limit_ = 100;

    void wait_search() {
        if (worker_.joinable()) worker_.join();
    }

    void error(int id, const char* code, const std::string& msg) {
        Json m = Json::object();
        m.set("message", Json::string(msg));
        emit("error id " + std::to_string(id) + " code " + code + " message64 " + b64url_encode(json_dump(m)));
    }

    void setoption(const std::string& line) {
        size_t n = line.find("name "), v = line.find(" value ");
        if (n == std::string::npos || v == std::string::npos) { error(0, "BAD_OPTION", "malformed setoption"); return; }
        std::string name = line.substr(n + 5, v - (n + 5)), value = line.substr(v + 7);
        if (name == "EvalFile") {
            // "kijin.nn" (default) = next to the exe; an invalid file silently falls back to the HCE
            wait_search();
            nnue::load(value == "kijin.nn" ? nnue::default_path() : value);
            emit("optionok name " + name + " value " + value);
            return;
        }
        const Option* opt = nullptr;
        for (const Option& o : OPTIONS)
            if (name == o.name) opt = &o;
        static const Option USE_NNUE = {"UseNNUE", 1, 0, 1};
        if (name == USE_NNUE.name) opt = &USE_NNUE;
        if (!opt) { error(0, "BAD_OPTION", "unknown option " + name); return; }
        int x = 0;
        if (!parse_int(value, x)) { error(0, "BAD_OPTION", "not an integer: " + value); return; }
        if (x < opt->lo || x > opt->hi) { error(0, "BAD_OPTION", "out of range"); return; }
        wait_search();
        if (name == "Hash") {
            try {
                eng_.set_hash_mb(x);
            } catch (const std::bad_alloc&) {  // K-15: keep the engine alive, fall back to a small table
                eng_.set_hash_mb(16);
                error(0, "BAD_OPTION", "cannot allocate Hash " + std::to_string(x) + " MB");
                return;
            }
        }
        else if (name == "Threads") eng_.set_threads(x);
        else if (name == "Depth") depth_limit_ = x;
        else if (name == "MoveOverhead") eng_.move_overhead_ms = x;
        else if (name == "DfpnPct") eng_.dfpn_pct = x;
        else if (name == "UseNNUE") nnue::set_use(x != 0);
        emit("optionok name " + name + " value " + std::to_string(x));
    }

    void position(std::istringstream& is) {
        std::string kind, payload, raw;
        is >> kind >> payload;
        wait_search();
        Json st;
        if (kind != "state64" || !b64url_decode(payload, raw) || !json_parse(raw, st)) { error(0, "BAD_POSITION", "cannot decode state"); return; }
        const Json* p = st.get("position");
        const Json* rep = st.get("repetition");
        const Json* res = st.get("result");
        const Json* ply = st.get("ply");
        std::string err;
        Position root;
        if (!p || !root.set_json(*p, &err)) { error(0, "BAD_POSITION", "position: " + err); return; }
        root.ply = ply && ply->type == Json::Int ? int(ply->i) : 0;
        // K-03: build the history aside and install it only when everything validated, so a
        // rejected "position" leaves the previous root and repetition counts intact.
        std::unordered_map<uint64_t, int> counts;
        const Json* entries = rep ? rep->get("entries") : nullptr;
        if (entries) {
            if (entries->type != Json::Arr) { error(0, "BAD_POSITION", "history: entries is not an array"); return; }
            for (const Json& e : entries->arr) {
                const Json* ep = e.get("position");
                const Json* cnt = e.get("count");
                Position q;
                if (!ep || !cnt || cnt->type != Json::Int || cnt->i < 1 || cnt->i > 3 || !q.set_json(*ep, &err)) {
                    error(0, "BAD_POSITION", "history: " + (err.empty() ? std::string("bad entry") : err));
                    return;
                }
                counts[q.key] += int(cnt->i);
            }
        }
        // occurrences() counts the root itself through game_counts; the search adds +1 for the
        // node being reached, so store counts "before" each position is reached again.
        eng_.game_counts = std::move(counts);
        eng_.root = root;
        result_ = res ? *res : Json::object();
        have_state_ = true;
        emit("positionok ply " + std::to_string(root.ply));
    }

    void go(std::istringstream& is) {
        std::string tok;
        int id = 0;
        Limits lim;
        lim.depth = depth_limit_;
        while (is >> tok) {
            auto num = [&]() { int64_t v = 0; is >> v; return v; };
            if (tok == "id") id = int(num());
            else if (tok == "movetime") lim.movetime = num();
            else if (tok == "camtime") lim.time[CAM] = num();
            else if (tok == "xanhtime") lim.time[XANH] = num();
            else if (tok == "caminc") lim.inc[CAM] = num();
            else if (tok == "xanhinc") lim.inc[XANH] = num();
            else if (tok == "camperiod") lim.period[CAM] = num();
            else if (tok == "xanhperiod") lim.period[XANH] = num();
            else if (tok == "infinite") lim.infinite = true;
            else if (tok == "depth") lim.depth = int(num());
            else if (tok == "nodes") lim.nodes = uint64_t(num());
        }
        eng_.stop = true;  // a "go" while searching stops that search first (K-02); never blocks on it
        wait_search();
        if (!have_state_) { error(id, "NO_POSITION", "position required"); return; }
        // K-04: no clock for the side to move and no other limit -> a safe default instead of an endless search
        if (!lim.infinite && lim.movetime <= 0 && lim.time[eng_.root.stm] < 0 && lim.depth >= depth_limit_ && lim.nodes == 0)
            lim.movetime = 1000;
        const Json* status = result_.get("status");
        if (status && status->type == Json::Str && status->s == "terminal") {
            emit("bestmove id " + std::to_string(id) + " none reason terminal result64 " + b64url_encode(json_dump(result_)));
            return;
        }
        eng_.new_search();  // before the thread starts: a following "stop" must not be lost (F-01)
        worker_ = std::thread([this, id, lim]() {
            int score = 0;
            Move best = eng_.think(lim, [id](const SearchInfo& si) {
                Json info = Json::object();
                info.set("schema", Json::string("clp.info/1"));
                info.set("id", Json::integer(id));
                info.set("depth", Json::integer(si.depth));
                info.set("nodes", Json::integer(int64_t(si.nodes)));
                info.set("time_ms", Json::integer(si.ms));
                info.set("multipv", Json::integer(1));
                Json sc = Json::object();
                if (std::abs(si.score) >= VALUE_MATE_BOUND) {
                    int plies = VALUE_MATE - std::abs(si.score);
                    sc.set("kind", Json::string("mate"));
                    sc.set("value", Json::integer(si.score > 0 ? plies : -plies));
                } else {
                    sc.set("kind", Json::string("cp"));
                    sc.set("value", Json::integer(si.score));
                }
                sc.set("perspective", Json::string("root"));
                info.set("score", sc);
                info.set("bound", Json::string("exact"));
                Json pv = Json::array();
                for (Move m : si.pv) pv.push(move_json(m));
                info.set("pv", pv);
                emit("info id " + std::to_string(id) + " info64 " + b64url_encode(json_dump(info)));
            }, &score);
            if (best == MOVE_NONE) {
                Json r = Json::object();
                emit("bestmove id " + std::to_string(id) + " none reason terminal result64 " + b64url_encode(json_dump(result_)));
            } else {
                emit("bestmove id " + std::to_string(id) + " move64 " + b64url_encode(json_dump(move_json(best))));
            }
        });
    }
};

}  // namespace

void run_protocol() {
    Protocol p;
    p.run();
}

}  // namespace kijin
