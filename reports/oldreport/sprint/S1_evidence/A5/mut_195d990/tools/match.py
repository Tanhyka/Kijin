"""Kijin match runner / referee (clp-ep 1).

Every move is validated and applied by the GUI referee (ref/gui/engine: legality, repetition
Dieu 4 / Dieu 5, checkmate, PAT). Illegal move, crash or timeout = loss for the offender.
Games are played in colour-swapped pairs per opening. Results are written as LPGF + JSON summary.

Time controls (--tc):
  150        -> 150 ms per move (movetime)
  1000       -> 1 s per move
  6000+400b  -> clock 6 s main + 0.4 s byoyomi per move (camtime/xanhtime/camperiod/xanhperiod)

Example:
  py -3.12 -I tools/match.py --a release/Kijin_v1-0.exe --b opponents/Homei_v1.exe --tc 150 \
      --games 20 --threads 4 --hash 256 --name ladder_v1 [--b-nnue opponents/homei_v46_gen1.nn]

Heavy-work rule: unless --light is given, a new game is started only while tools/window.py says OPEN,
and no new game starts once the window closes (there is no resume: rerun a cut match from the start).
"""
import argparse, base64, json, math, pathlib, queue, random, subprocess, sys, threading, time

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "ref" / "gui"))
sys.path.insert(0, str(ROOT / "tools"))
from engine.game import Game                                   # noqa: E402
from engine.protocol import export_game, apply_wire            # noqa: E402
from engine.lppn import from_lppn                              # noqa: E402
from engine.records import export_record                       # noqa: E402
from engine.pieces import Player                               # noqa: E402
import window                                                  # noqa: E402

TOL_MS = 100       # wall-clock tolerance over the allowed time before a move counts as a timeout
MAX_PLIES = 600    # harness draw limit


def enc(v):
    return base64.urlsafe_b64encode(json.dumps(v, ensure_ascii=False, separators=(",", ":")).encode()).decode().rstrip("=")


def dec(s):
    return json.loads(base64.urlsafe_b64decode(s + "=" * (-len(s) % 4)))


def parse_tc(tc):
    if tc.endswith("b") and "+" in tc:
        main, byo = tc[:-1].split("+")
        return {"kind": "clock", "main": int(main), "byo": int(byo)}
    return {"kind": "movetime", "ms": int(tc)}


class EngineProc:
    def __init__(self, path, options):
        self.path = str(pathlib.Path(path).resolve())
        self.p = subprocess.Popen([self.path], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                  stderr=subprocess.DEVNULL, text=True, bufsize=1,
                                  cwd=str(pathlib.Path(self.path).parent))
        self.name, self.opts, self.rid = pathlib.Path(path).stem, {}, 0
        self.send("clp 1")
        for line in self.until(lambda l: l == "clpok", 10):
            if line.startswith("id name "):
                self.name = line[8:]
            elif line.startswith("option name "):
                self.opts[line.split()[2]] = line
        for k, v in options.items():
            if k in self.opts and v is not None:
                self.send(f"setoption name {k} value {v}")
        self.send("isready")
        self.until(lambda l: l == "readyok", 30)

    def send(self, s):
        self.p.stdin.write(s + "\n"); self.p.stdin.flush()

    def _reader(self):
        for line in self.p.stdout:
            self._q.put(line)
        self._q.put(None)

    def until(self, pred, timeout):
        # stdout is read by a thread, so the deadline holds even if the engine prints nothing (F-09)
        if not hasattr(self, "_q"):
            self._q = queue.Queue()
            threading.Thread(target=self._reader, daemon=True).start()
        out, end = [], time.monotonic() + timeout
        while True:
            left = end - time.monotonic()
            if left <= 0:
                raise TimeoutError("engine timeout")
            try:
                line = self._q.get(timeout=left)
            except queue.Empty:
                raise TimeoutError("engine timeout")
            if line is None:
                raise RuntimeError("engine exited")
            line = line.strip(); out.append(line)
            if pred(line):
                return out

    def go(self, state, go_args, timeout_s):
        self.send("position state64 " + enc(state))
        reply = self.until(lambda l: l.startswith("positionok") or l.startswith("error"), 10)[-1]
        if reply.startswith("error"):  # do not let the engine search its previous position (F-12)
            raise RuntimeError("position rejected: " + reply[:80])
        self.rid += 1
        t0 = time.perf_counter()
        self.send(f"go id {self.rid} {go_args}")
        lines = self.until(lambda l: l.startswith(f"bestmove id {self.rid}"), timeout_s)
        ms = (time.perf_counter() - t0) * 1000
        info = None
        for l in lines:
            if l.startswith(f"info id {self.rid} info64 "):
                info = dec(l.split()[4])
        parts = lines[-1].split()
        move = dec(parts[4]) if len(parts) >= 5 and parts[3] == "move64" else None
        return move, ms, info

    def close(self):
        try:
            self.send("quit"); self.p.wait(3)
        except Exception:
            self.p.kill()


def play_game(a_path, b_path, a_opts, b_opts, a_is_cam, opening, tc):
    """Returns dict(result 'A'|'B'|'D', reason, plies, record, ...)."""
    game = Game()
    if opening:
        pos = from_lppn(opening)
        game.set_base_position(pos.board, pos.turn)
    engines = {}
    try:
        engines["A"] = EngineProc(a_path, a_opts)
        engines["B"] = EngineProc(b_path, b_opts)
    except Exception as e:
        for e2 in engines.values():
            e2.close()
        # same keys as a played game, so the caller and summarize() never fail on it (F-08)
        return {"result": "D", "reason": f"startup failure: {e}", "plies": 0, "record": "",
                "a_is_cam": a_is_cam, "max_ms": {"A": 0.0, "B": 0.0}}
    side_of = {Player.CAM: "A" if a_is_cam else "B", Player.XANH: "B" if a_is_cam else "A"}
    clock = {Player.CAM: tc.get("main", 0), Player.XANH: tc.get("main", 0)}
    result = reason = None
    plies = 0
    max_ms = {"A": 0.0, "B": 0.0}
    try:
        while game.result is None:
            if plies >= MAX_PLIES:
                result, reason = "D", "max_plies"
                break
            mover = game.current
            who = side_of[mover]
            state = export_game(game)
            if tc["kind"] == "movetime":
                go_args, allowed = f"movetime {tc['ms']}", tc["ms"]
            else:
                ct, xt = clock[Player.CAM], clock[Player.XANH]
                go_args = (f"camtime {ct} xanhtime {xt} caminc 0 xanhinc 0 "
                           f"camperiod {tc['byo']} xanhperiod {tc['byo']}")
                allowed = clock[mover] + tc["byo"]
            try:
                move, ms, _ = engines[who].go(state, go_args, (allowed + TOL_MS) / 1000 + 5)
            except Exception as e:
                result, reason = ("B" if who == "A" else "A"), f"{who} crash/no reply: {e}"
                break
            max_ms[who] = max(max_ms[who], ms)
            if ms > allowed + TOL_MS:
                result, reason = ("B" if who == "A" else "A"), f"{who} timeout {ms:.0f}ms > {allowed}ms"
                break
            if tc["kind"] == "clock":
                clock[mover] = max(0, clock[mover] - int(ms))
            if move is None:
                result, reason = ("B" if who == "A" else "A"), f"{who} returned no move"
                break
            try:
                apply_wire(game, move, check_terminal=True)
            except Exception as e:
                result, reason = ("B" if who == "A" else "A"), f"{who} illegal move {move}: {e}"
                break
            plies += 1
        if result is None:
            text = game.result or ""
            if "Hoa" in text or "Draw" in text:
                result, reason = "D", text
            else:
                loser_cam = text.startswith("CAM thua") or text.startswith("XANH thang")
                winner = Player.XANH if loser_cam else Player.CAM
                result, reason = side_of[winner], text
    finally:
        for e in engines.values():
            e.close()
    cam_name = engines["A"].name if a_is_cam else engines["B"].name
    xanh_name = engines["B"].name if a_is_cam else engines["A"].name
    try:
        record = export_record(game, {"result_reason": reason}, player_cam=cam_name, player_xanh=xanh_name)
    except Exception:
        record = ""
    return {"result": result, "reason": reason, "plies": plies, "record": record,
            "a_is_cam": a_is_cam, "max_ms": max_ms}


def elo_from_score(p):
    p = min(max(p, 1e-6), 1 - 1e-6)
    return -400 * math.log10(1 / p - 1)


def summarize(games):
    w = sum(g["result"] == "A" for g in games); l = sum(g["result"] == "B" for g in games)
    d = len(games) - w - l
    n = len(games)
    if not n:
        return {"games": 0}
    score = (w + 0.5 * d) / n
    var = (w * (1 - score) ** 2 + l * score ** 2 + d * (0.5 - score) ** 2) / n
    se = math.sqrt(var / n) if n > 1 else 0.5
    los = 0.5 * (1 + math.erf((w - l) / math.sqrt(2 * (w + l)))) if w + l else 0.5
    # pentanomial over complete pairs
    pent = [0] * 5
    for i in range(0, len(games) - 1, 2):
        s = sum({"A": 2, "D": 1, "B": 0}[g["result"]] for g in games[i:i + 2])
        pent[s] += 1
    return {"games": n, "wins": w, "losses": l, "draws": d, "score": round(score, 4),
            "elo": round(elo_from_score(score), 1),
            "elo_ci95": [round(elo_from_score(max(score - 1.96 * se, 1e-6)), 1), round(elo_from_score(min(score + 1.96 * se, 1 - 1e-6)), 1)],
            "los": round(los, 4), "pentanomial": pent,
            "a_cam": [sum(g["result"] == "A" for g in games if g["a_is_cam"]), sum(g["a_is_cam"] for g in games)],
            "a_xanh": [sum(g["result"] == "A" for g in games if not g["a_is_cam"]), sum(not g["a_is_cam"] for g in games)],
            "timeouts": sum("timeout" in (g["reason"] or "") for g in games),
            "illegal": sum("illegal" in (g["reason"] or "") for g in games),
            "crashes": sum("crash" in (g["reason"] or "") for g in games),
            "startup_failures": sum((g["reason"] or "").startswith("startup failure") for g in games),
            "faults": side_faults(games)}


def side_faults(games):
    """Faults per side from the reasons written by play_game ("<side> timeout ...", F-10)."""
    kinds = (("timeout", " timeout "), ("crash", " crash/no reply"), ("illegal", " illegal move"), ("no_move", " returned no move"))
    out = {s: {k: 0 for k, _ in kinds} for s in ("A", "B")}
    for g in games:
        why = g["reason"] or ""
        side = why[:1]
        if side in out and why[1:2] == " ":
            for k, pat in kinds:
                if why[1:].startswith(pat):
                    out[side][k] += 1
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--a", required=True); ap.add_argument("--b", required=True)
    ap.add_argument("--tc", default="150"); ap.add_argument("--games", type=int, default=2)
    ap.add_argument("--threads", type=int, default=1); ap.add_argument("--hash", type=int, default=64)
    ap.add_argument("--b-threads", type=int); ap.add_argument("--b-hash", type=int)
    ap.add_argument("--b-nnue", help="NNUEFile for engine B (Homei v4-6)")
    ap.add_argument("--b-book", type=int, default=1)
    ap.add_argument("--openings", help="file with one LPPN per line ('startpos' allowed)")
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--concurrency", type=int, default=1)
    ap.add_argument("--name", default=None)
    ap.add_argument("--light", action="store_true", help="ignore the compute window (short smoke tests only)")
    ap.add_argument("--stop-los", type=float, default=0.0, help="stop early when LOS <= x or >= 1-x (after 20 games)")
    ap.add_argument("--fast-pass", type=float, default=0.0, help="stop early when score >= x after 60 games")
    ap.add_argument("--minutes", type=float, default=0.0, help="do not start new games after this many minutes")
    a = ap.parse_args()

    if not a.light and not window.can_start():
        print("window CLOSED:", window.state(), "next open", window.next_open()); sys.exit(2)
    total_threads = (a.threads + (a.b_threads or a.threads)) * a.concurrency
    if total_threads > window.MAX_THREADS:
        print(f"refusing: {total_threads} threads > {window.MAX_THREADS}"); sys.exit(2)

    tc = parse_tc(a.tc)
    name = a.name or f"{pathlib.Path(a.a).stem}_vs_{pathlib.Path(a.b).stem}_{a.tc}_{time.strftime('%Y%m%d_%H%M%S')}"
    out_dir = ROOT / "games" / name
    out_dir.mkdir(parents=True, exist_ok=True)
    openings = [None]
    if a.openings:
        openings = [None if l.strip() == "startpos" else l.strip()
                    for l in pathlib.Path(a.openings).read_text(encoding="utf8").splitlines() if l.strip() and not l.startswith("#")]
        random.Random(a.seed).shuffle(openings)
    a_opts = {"Threads": a.threads, "Hash": a.hash}
    b_opts = {"Threads": a.b_threads or a.threads, "Hash": a.b_hash or a.hash, "OwnBook": a.b_book, "UseNNUE": 1 if a.b_nnue else None,
              "NNUEFile": str(pathlib.Path(a.b_nnue).resolve()) if a.b_nnue else None}

    jobs = [(i, openings[(i // 2) % len(openings)], i % 2 == 0) for i in range(a.games)]
    results = {}
    deadline = time.time() + a.minutes * 60 if a.minutes else None

    def may_start():
        if deadline and time.time() > deadline:
            return False
        return a.light or window.can_start()

    # one process per running game: the Python referee is CPU-heavy and must not share a GIL
    from concurrent.futures import ProcessPoolExecutor, FIRST_COMPLETED, wait
    stopping = False
    with ProcessPoolExecutor(max_workers=a.concurrency) as ex:
        running = {}
        while True:
            while not stopping and jobs and len(running) < a.concurrency and may_start():
                i, opening, a_cam = jobs.pop(0)
                running[ex.submit(play_game, a.a, a.b, a_opts, b_opts, a_cam, opening, tc)] = i
            if not running:
                break
            finished, _ = wait(list(running), return_when=FIRST_COMPLETED)
            for f in finished:
                i = running.pop(f)
                g = f.result()
                (out_dir / f"game_{i:04d}.lpgf").write_text(g.pop("record") or "", encoding="utf8")
                results[i] = g
                done = [results[k] for k in sorted(results)]
                s = summarize(done)
                print(f"[{len(done)}/{a.games}] game {i}: {g['result']} ({g['reason']}, {g['plies']} plies, "
                      f"max {g['max_ms']['A']:.0f}/{g['max_ms']['B']:.0f} ms)  "
                      f"W{s['wins']} L{s['losses']} D{s['draws']} score {s['score']} elo {s['elo']} LOS {s['los']}", flush=True)
                if a.stop_los and len(done) >= 20 and (s["los"] <= a.stop_los or s["los"] >= 1 - a.stop_los):
                    stopping = True
                if a.fast_pass and len(done) >= 60 and s["score"] >= a.fast_pass:
                    stopping = True
            if not may_start():
                stopping = True
    done = [results[k] for k in sorted(results)]
    summary = {"name": name, "a": a.a, "b": a.b, "tc": a.tc, "threads": a.threads, "hash": a.hash,
               "b_nnue": a.b_nnue, "tolerance_ms": TOL_MS, "max_plies": MAX_PLIES, **summarize(done),
               "games_detail": done}
    (out_dir / "summary.json").write_text(json.dumps(summary, ensure_ascii=False, indent=1), encoding="utf8")
    print(json.dumps({k: v for k, v in summary.items() if k != "games_detail"}, ensure_ascii=False))


if __name__ == "__main__":
    main()
