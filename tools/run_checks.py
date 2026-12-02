"""Kijin regression and robustness checks (sprint S1, reports/sprint/S1_agreed.md).

Runs every test one after another (no parallel tests; B6/B8 use Threads=4 inside the engine),
prints a PASS/FAIL table and exits 1 if anything failed.

Usage: py -3.12 -I tools/run_checks.py [--exe Kijinengine/build/build-clang/kijin.exe] [--only f01,b4] [--seed 1]
       [--positions file.lppn]   (B6/B8 mid-game positions, one LPPN per line; default: randpos)
       [--tools-root DIR]        (tree whose tools/match.py is tested; default: this tree)
"""
import argparse, base64, importlib.util, json, pathlib, queue, random, re, subprocess, sys, threading, time

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "ref" / "gui"))
from engine.game import Game                       # noqa: E402
from engine.protocol import export_game, apply_wire  # noqa: E402
from engine.lppn import from_lppn                  # noqa: E402

START_LPPN = "lppn1 X2K2S2T2V2T2S2K2X2/9/B2B2B2B2B2B2B2B2B2/9/9/9/b0b0b0b0b0b0b0b0b0/9/x0k0s0t0v0t0s0k0x0 c LP/LP -/- 0"


class Fail(AssertionError):
    pass


def check(cond, msg):
    if not cond:
        raise Fail(msg)


# ------------------------------------------------------------------ engine helpers

def dev(exe, lines, timeout=120):
    """Runs developer commands (dummy first line for a possible BOM). Returns (returncode, stdout lines)."""
    text = "x\n" + "\n".join(lines) + "\nquit\n"
    p = subprocess.run([exe], input=text, capture_output=True, text=True, timeout=timeout)
    return p.returncode, p.stdout.splitlines()


class Proto:
    """clp-ep 1 session with a reader thread, so every wait has a real timeout."""

    def __init__(self, exe):
        self.p = subprocess.Popen([exe], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1)
        self.q = queue.Queue()
        threading.Thread(target=self._read, daemon=True).start()
        self.send("clp 1")
        self.wait(lambda l: l == "clpok", 10)

    def _read(self):
        for line in self.p.stdout:
            self.q.put(line.rstrip("\n"))
        self.q.put(None)

    def send(self, s):
        self.p.stdin.write(s + "\n")
        self.p.stdin.flush()

    def wait(self, pred, timeout):
        """Lines up to the first matching one; raises Fail on timeout or exit."""
        out, end = [], time.monotonic() + timeout
        while True:
            left = end - time.monotonic()
            if left <= 0:
                raise Fail(f"no matching reply within {timeout}s (last: {[l[:60] for l in out[-3:]]})")
            try:
                line = self.q.get(timeout=left)
            except queue.Empty:
                continue
            if line is None:
                raise Fail(f"engine exited (code {self.p.poll()}), last: {out[-3:]}")
            out.append(line)
            if pred(line):
                return out

    def option(self, name, value):
        self.send(f"setoption name {name} value {value}")
        self.wait(lambda l: l.startswith("optionok") or l.startswith("error"), 30)

    def position(self, state):
        self.send("position state64 " + enc(state))
        return self.wait(lambda l: l.startswith("positionok") or l.startswith("error"), 10)[-1]

    def close(self, timeout=2.0):
        """quit; returns (exit code, seconds to exit) or kills after timeout."""
        t0 = time.perf_counter()
        try:
            self.send("quit")
            self.p.wait(timeout)
            return self.p.returncode, time.perf_counter() - t0
        except Exception:
            self.p.kill()
            return None, time.perf_counter() - t0


def enc(v):
    return base64.urlsafe_b64encode(json.dumps(v, separators=(",", ":")).encode()).decode().rstrip("=")


def dec(s):
    return json.loads(base64.urlsafe_b64decode(s + "=" * (-len(s) % 4)))


def game_of(lppn):
    g = Game()
    if lppn != START_LPPN:
        pos = from_lppn(lppn)
        g.set_base_position(pos.board, pos.turn)
    return g


def legal_on(lppn, move):
    try:
        apply_wire(game_of(lppn), move, check_terminal=True)
        return True
    except Exception:
        return False


def bestmove(lines, rid):
    last = lines[-1].split()
    check(last[:3] == ["bestmove", "id", str(rid)], f"unexpected reply {lines[-1][:80]}")
    check(sum(l.startswith(f"bestmove id {rid} ") for l in lines) == 1, "more than one bestmove")
    return dec(last[4]) if len(last) >= 5 and last[3] == "move64" else None


def mid_positions(exe, seed, n=4):
    _, out = dev(exe, [f"randpos {n * 3} {seed} 60"])
    lp = [l for l in out if l.startswith("lppn1")]
    rng = random.Random(seed)
    good = []
    for l in lp:
        try:
            if game_of(l).result is None and export_game(game_of(l)):
                good.append(l)
        except Exception:
            pass
    rng.shuffle(good)
    return good[:n]


# ------------------------------------------------------------------ tests: findings (A5)

def t_f01(a):
    """F-01: stop sent right after go infinite must always end the search."""
    e = Proto(a.exe)
    try:
        st = export_game(Game())
        for i in range(1, 51):
            e.position(st)
            e.send(f"go id {i} infinite\nstop")
            lines = e.wait(lambda l: l.startswith(f"bestmove id {i} "), 3)
            check(bestmove(lines, i) is not None, "bestmove none")
    finally:
        e.close()
    return "50/50 stops honoured"


def t_f02(a):
    """F-02: isready during a running search answers readyok at once."""
    e = Proto(a.exe)
    try:
        e.position(export_game(Game()))
        e.send("go id 1 infinite")
        time.sleep(0.2)
        t0 = time.perf_counter()
        e.send("isready")
        e.wait(lambda l: l == "readyok", 1)
        dt = time.perf_counter() - t0
        e.send("stop")
        e.wait(lambda l: l.startswith("bestmove id 1 "), 3)
    finally:
        e.close()
    return f"readyok after {dt * 1000:.0f} ms"


def t_f03(a):
    """F-03: dev commands lppn / child without argument do not crash."""
    rc, out = dev(a.exe, ["lppn", "child", "print"], 30)
    check(rc == 0, f"exit code {rc}")
    check(any(l.startswith("lppn1 ") for l in out), "print gave no position")
    return "ok"


def t_f04(a):
    """F-04: randpos / selfcheck / mate1check with maxply 0 do not crash."""
    rc, out = dev(a.exe, ["selfcheck 3 1 0", "mate1check 3 1 0", "randpos 2 1 0", "print"], 30)
    check(rc == 0, f"exit code {rc}")
    check(any(l.startswith("lppn1 ") and "LP/LP" in l for l in out), "print missing after the calls")
    return "ok"


def t_f06(a):
    """F-06: a rejected LPPN leaves the previous position untouched."""
    rc, out = dev(a.exe, ["startpos", "lppn lppn1 9/9/9/9/9/9/9/9/9 z -/- -/- 0", "print"], 30)
    check(rc == 0, f"exit code {rc}")
    printed = [l for l in out if l.startswith("lppn1 ")]
    check(printed and printed[-1] == START_LPPN, f"position after rejected LPPN: {printed[-1:]}")
    return "ok"


def t_f07(a):
    """F-07: state64 positions with a king inside a stack / mixed stack / two kings are rejected."""
    base = export_game(Game())
    bad = []
    s1 = json.loads(json.dumps(base))
    s1["position"]["board"][40] = [{"type": "BINH", "owner": "CAM", "facing": 2}, {"type": "VUONG", "owner": "CAM", "facing": 2}]
    bad.append(("king in stack", s1))
    s2 = json.loads(json.dumps(base))
    s2["position"]["board"][40] = [{"type": "BINH", "owner": "CAM", "facing": 2}, {"type": "BINH", "owner": "XANH", "facing": 0}]
    bad.append(("mixed stack", s2))
    s3 = json.loads(json.dumps(base))
    s3["position"]["board"][40] = [{"type": "VUONG", "owner": "CAM", "facing": 2}]
    bad.append(("two kings", s3))
    e = Proto(a.exe)
    try:
        for name, st in bad:
            r = e.position(st)
            check(r.startswith("error"), f"{name}: accepted ({r[:40]})")
        check(e.position(base).startswith("positionok"), "valid start position rejected")
    finally:
        e.close()
    return "3/3 rejected"


def load_match(root):
    spec = importlib.util.spec_from_file_location("kijin_match_under_test", str(pathlib.Path(root) / "tools" / "match.py"))
    m = importlib.util.module_from_spec(spec)
    sys.path.insert(0, str(pathlib.Path(root) / "tools"))
    spec.loader.exec_module(m)
    return m


def t_f08(a):
    """F-08: match.py survives an engine that cannot start and counts it."""
    name = f"S1_test_f08_{int(time.time())}"
    p = subprocess.run([sys.executable, "-I", str(pathlib.Path(a.tools_root) / "tools" / "match.py"), "--a", a.exe,
                        "--b", str(ROOT / "opponents" / "no_such_engine.exe"), "--tc", "150", "--games", "2",
                        "--light", "--name", name], capture_output=True, text=True, timeout=120, cwd=str(a.tools_root))
    check(p.returncode == 0, f"match.py exit {p.returncode}: {p.stderr.strip().splitlines()[-1:] }")
    s = json.loads((pathlib.Path(a.tools_root) / "games" / name / "summary.json").read_text(encoding="utf8"))
    check(s.get("startup_failures") == 2, f"startup_failures = {s.get('startup_failures')}")
    return "startup failures counted"


def t_f09(a):
    """F-09: EngineProc.until times out even when the engine prints nothing."""
    m = load_match(a.tools_root)
    ep = m.EngineProc.__new__(m.EngineProc)
    ep.p = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(30)"], stdin=subprocess.PIPE,
                            stdout=subprocess.PIPE, text=True)
    res = {}

    def run():
        try:
            ep.until(lambda l: False, 1)
            res["r"] = "returned"
        except Exception as ex:
            res["r"] = type(ex).__name__

    th = threading.Thread(target=run, daemon=True)
    th.start()
    th.join(4)
    ep.p.kill()
    check(not th.is_alive(), "until() still blocked after 4 s with a 1 s timeout")
    check(res.get("r") == "TimeoutError", f"until() ended with {res.get('r')}")
    return "TimeoutError after 1 s"


def t_f10(a):
    """F-10: summary counts faults per side, including 'returned no move' and startup failures."""
    m = load_match(a.tools_root)
    g = lambda r, why, cam: {"result": r, "reason": why, "plies": 5, "a_is_cam": cam, "max_ms": {"A": 0, "B": 0}}
    games = [g("B", "A timeout 300ms > 150ms", True), g("A", "B crash/no reply: x", False),
             g("B", "A returned no move", True), g("A", "B illegal move {}: y", False),
             g("D", "startup failure: z", True)]
    s = m.summarize(games)
    want = {"A": {"timeout": 1, "crash": 0, "illegal": 0, "no_move": 1},
            "B": {"timeout": 0, "crash": 1, "illegal": 1, "no_move": 0}}
    check(s.get("faults") == want, f"faults = {s.get('faults')}")
    check(s.get("startup_failures") == 1, f"startup_failures = {s.get('startup_failures')}")
    return "per-side faults ok"


# ------------------------------------------------------------------ tests: criteria B3, B4, B5, B6, B8

def t_b3(a):
    """B3: selfcheck 2000 and mate1check 2000 on 3 seeds, no FAIL, mate nodes seen."""
    mates = mated = 0
    for s in (a.seed, a.seed + 1, a.seed + 2):
        for cmd in ("selfcheck", "mate1check"):
            rc, out = dev(a.exe, [f"{cmd} 2000 {s} 200"], 900)
            check(rc == 0, f"{cmd} seed {s}: exit {rc}")
            fails = [l for l in out if l.startswith("FAIL")]
            check(not fails, f"{cmd} seed {s}: {fails[0][:120] if fails else ''}")
            ok = [l for l in out if l.startswith("OK nodes=2000 ")]
            check(ok, f"{cmd} seed {s}: no 'OK nodes=2000' line")
            kv = dict(x.split("=") for x in ok[0].split() if "=" in x and x.count("=") == 1)
            if cmd == "mate1check":
                mates += int(kv.get("mate_nodes", 0)); mated += int(kv.get("mated_children", 0))
    check(mates > 0 and mated > 0, f"mate_nodes={mates} mated_children={mated}")
    return f"mate_nodes={mates} mated_children={mated}"


def lppn_variants(lp):
    """Single-component edits of an LPPN: (name, new lppn)."""
    f = lp.split()
    out = []
    f2 = list(f); f2[2] = "x" if f[2] == "c" else "c"; out.append(("turn", " ".join(f2)))
    res = f[3].split("/")
    for side in (0, 1):
        r = list(res)
        cur = "" if r[side] == "-" else r[side]
        cur = cur.replace("L", "") if "L" in cur else "L" + cur  # toggle the LONG reserve
        r[side] = cur or "-"
        f2 = list(f); f2[3] = "/".join(r); out.append((f"reserve{side}", " ".join(f2)))
    pz = f[4].split("/")
    for side in (0, 1):
        for delta in (+1, -1):
            p = list(pz)
            cur = "" if p[side] == "-" else p[side]
            if delta > 0:
                cur += "B"  # BINH is the last type, so appending keeps the canonical order
            elif cur:
                cur = cur[:-1]
            else:
                continue
            p[side] = cur or "-"
            f2 = list(f); f2[4] = "/".join(p); out.append((f"pris{side}{delta:+d}", " ".join(f2)))
    b = f[1]
    i = b.find("[")
    while i >= 0:
        j = b.find("]", i)
        toks = [b[k:k + 2] for k in range(i + 1, j, 2)]
        if len(toks) >= 2 and toks[-1] != toks[-2]:
            toks[-1], toks[-2] = toks[-2], toks[-1]
            f2 = list(f); f2[1] = b[:i + 1] + "".join(toks) + b[j:]; out.append(("stack-swap", " ".join(f2)))
            break
        i = b.find("[", j)
    return out


def t_b4(a):
    """B4: incremental key == recomputed key over >= 200 000 moves; every key component changes the key."""
    total = 0
    for s in range(a.seed, a.seed + 5):
        rc, out = dev(a.exe, [f"selfcheck 400 {s} 200"], 900)
        check(rc == 0 and not any(l.startswith("FAIL") for l in out), f"selfcheck seed {s} failed")
        ok = [l for l in out if l.startswith("OK nodes=")]
        check(ok and "keys_checked=" in ok[0], "no keys_checked field (needs the S1 test hook)")
        total += int(ok[0].split("keys_checked=")[1].split()[0])
    check(total >= 200000, f"only {total} moves checked")
    _, out = dev(a.exe, [f"randpos 1000 {a.seed} 160"], 300)
    positions = [l for l in out if l.startswith("lppn1")][:1000]
    check(len(positions) >= 1000, f"only {len(positions)} positions")
    cmds, plan = [], []
    for lp in positions:
        cmds += [f"lppn {lp}", "key", f"lppn {lp}", "key"]
        plan.append(("same", lp))
        for name, v in lppn_variants(lp):
            cmds += [f"lppn {lp}", "key", f"lppn {v}", "key"]
            plan.append((name, v))
    _, out = dev(a.exe, cmds, 600)
    keys = [l for l in out if l.startswith("key ")]
    errs = [l for l in out if l.startswith("error ") and l != "error unknown command"]  # the dummy "x" line
    check(not errs, f"variant rejected: {errs[:2]}")
    check(len(keys) == 2 * len(plan), f"{len(keys)} key lines for {len(plan)} pairs")
    bad = 0
    for i, (name, v) in enumerate(plan):
        k0, k1 = keys[2 * i].split(), keys[2 * i + 1].split()
        check(k0[1] == k0[3] and k1[1] == k1[3], f"incremental != computed key at {name}")
        if (name == "same") != (k0[1] == k1[1]):
            bad += 1
    check(bad == 0, f"{bad} key-component violations")
    return f"{total} moves, {len(plan)} key pairs"


def t_b5(a):
    """B5: fuzz LPPN (dev), state64 payloads and random protocol lines: no crash, no hang."""
    rng = random.Random(a.seed)
    alphabet = "lppn1 /0123456789[]VTSKXLPBvtskxlpbcx-"
    lines = []
    base = START_LPPN
    for _ in range(10000):
        r = rng.random()
        if r < 0.4:
            s = list(base); k = rng.randrange(len(s)); s[k] = rng.choice(alphabet); lines.append("lppn " + "".join(s))
        elif r < 0.7:
            lines.append("lppn " + base[:rng.randrange(len(base))])
        elif r < 0.85:
            lines.append("lppn lppn1 " + "".join(rng.choice(alphabet) for _ in range(rng.randrange(1, 120))))
        else:
            lines.append("lppn lppn1 [" + "B2" * rng.randrange(30, 45) + "]8/9/9/9/9/9/9/9/9 c -/- -/- 0")
    lines += ["startpos", "print"]
    rc, out = dev(a.exe, lines, 300)
    check(rc == 0, f"dev lppn fuzz: exit {rc}")
    check(out and out[-1] == START_LPPN, "dev lppn fuzz: process did not reach the end")
    e = Proto(a.exe)
    try:
        st = export_game(Game())
        good = enc(st)
        for i in range(10000):
            r = rng.random()
            if r < 0.3:
                s = list(good); s[rng.randrange(len(s))] = rng.choice("ABCxyz-_=!"); payload = "".join(s)
            elif r < 0.5:
                payload = good[:rng.randrange(len(good))]
            elif r < 0.8:
                bad = json.loads(json.dumps(st))
                sq = rng.randrange(81)
                choice = rng.randrange(6)
                if choice == 0: bad["position"]["board"][sq] = [{"type": "BINH", "owner": "CAM", "facing": 0}] * rng.randrange(36, 45)
                elif choice == 1: bad["position"]["board"][sq] = [{"type": "BINH", "owner": "CAM", "facing": rng.choice([-1, 4, 99, 2**40])}]
                elif choice == 2: bad["position"].pop(rng.choice(["board", "to_move", "reserve", "prisoners"]))
                elif choice == 3: bad["position"]["board"] = bad["position"]["board"][:rng.randrange(81)]
                elif choice == 4: bad["position"]["to_move"] = rng.choice(["", "cam", 3, None])
                else: bad["repetition"] = {"entries": [{"position": 5, "count": "x"}]}
                payload = enc(bad)
            else:
                payload = base64.urlsafe_b64encode(bytes(rng.randrange(256) for _ in range(rng.randrange(1, 200)))).decode()
            e.send("position state64 " + payload)
            if i % 500 == 499:
                e.send("isready")
                e.wait(lambda l: l == "readyok", 5)
        # random protocol lines from a small grammar
        words = ["isready", "newgame", "stop", "position state64 " + good, "position", "go", "foo bar", "",
                 "setoption name Threads value 2", "setoption name Hash value 16", "setoption name Nope value 1",
                 "setoption name Threads", "go depth 2", "go nodes 2000", "go movetime 30", "go movetime 20 depth 3"]
        for i in range(2000):
            w = rng.choice(words)
            if w.startswith("go"):  # unique id, so stale replies never match
                gid = 1000 + i
                w = f"go id {gid}" + w[2:]
                mine = lambda l, gid=gid: l.startswith(f"bestmove id {gid} ") or l.startswith(f"error id {gid} ")
                e.send(w)
                try:
                    e.wait(mine, 1)
                except Fail:  # "go" without limits searches until stopped
                    e.send("stop")
                    e.wait(mine, 5)
                continue
            e.send(w)
            if w in ("isready", "newgame"):
                e.wait(lambda l: l in ("readyok", "newgameok"), 5)
        e.send("isready")
        e.wait(lambda l: l == "readyok", 5)
    finally:
        code, secs = e.close()
    check(code == 0 and secs <= 2, f"quit: exit {code} after {secs:.1f}s")
    return "10000 LPPN + 10000 state64 + 2000 commands"


def timed_go(e, rid, args):
    t0 = time.perf_counter()
    e.send(f"go id {rid} {args}")
    lines = e.wait(lambda l: l.startswith(f"bestmove id {rid} "), 30)
    return lines, (time.perf_counter() - t0) * 1000


def t_b6(a):
    """B6: time limits per go form, Threads 1 and 4, 5 positions x 3 runs."""
    pos = [START_LPPN] + (a.mid or mid_positions(a.exe, a.seed))
    check(len(pos) >= 5, f"only {len(pos)} positions")
    worst = {}
    for threads in (1, 4):
        e = Proto(a.exe)
        try:
            e.option("Threads", threads)
            e.option("Hash", 256)
            rid = 0
            for pi, lp in enumerate(pos):
                st = export_game(game_of(lp))
                cases = [("movetime 150", "movetime 150", 180), ("movetime 1000", "movetime 1000", 1030),
                         ("clock", "camtime 6000 xanhtime 6000 camperiod 400 xanhperiod 400", 500 if pi == 0 else 6000 / 4 + 400),
                         ("byo", "camtime 0 xanhtime 0 camperiod 400 xanhperiod 400", 430),
                         ("inc", "camtime 6000 xanhtime 6000 caminc 100 xanhinc 100", 6000 / 4 + 130)]
                for _ in range(3):
                    for name, args, limit in cases:
                        rid += 1
                        e.position(st)
                        lines, ms = timed_go(e, rid, args)
                        mv = bestmove(lines, rid)
                        check(mv is not None and legal_on(lp, mv), f"{name} T{threads} pos{pi}: no legal move")
                        check(ms <= limit, f"{name} T{threads} pos{pi}: {ms:.0f} ms > {limit:.0f}")
                        worst[name] = max(worst.get(name, 0), ms)
                    # infinite + stop after 200 ms
                    rid += 1
                    e.position(st)
                    e.send(f"go id {rid} infinite")
                    time.sleep(0.2)
                    t0 = time.perf_counter()
                    e.send("stop")
                    lines = e.wait(lambda l: l.startswith(f"bestmove id {rid} "), 5)
                    ms = (time.perf_counter() - t0) * 1000
                    mv = bestmove(lines, rid)
                    check(mv is not None and legal_on(lp, mv), f"infinite T{threads} pos{pi}: no legal move")
                    check(ms <= 100, f"stop T{threads} pos{pi}: {ms:.0f} ms > 100")
                    worst["stop"] = max(worst.get("stop", 0), ms)
                # depth and nodes (once per position)
                rid += 1
                e.position(st)
                lines, _ = timed_go(e, rid, "depth 6")
                depths = [dec(l.split()[4])["depth"] for l in lines if l.startswith(f"info id {rid} info64 ")]
                check(6 in depths, f"depth 6 T{threads} pos{pi}: depths {depths[-3:]}")
                rid += 1
                e.position(st)
                lines, _ = timed_go(e, rid, "nodes 100000")
                nodes = [dec(l.split()[4])["nodes"] for l in lines if l.startswith(f"info id {rid} info64 ")]
                cap = 110000 if threads == 1 else 120000
                check(nodes and nodes[-1] <= cap, f"nodes T{threads} pos{pi}: {nodes[-1:]} > {cap}")
        finally:
            e.close()
    return " ".join(f"{k}<={v:.0f}ms" for k, v in worst.items())


def t_b8(a):
    """B8: bench stability, repeated 4-thread searches, stop at random delays, Threads changes, quit while searching."""
    benches = []
    for _ in range(3):
        _, out = dev(a.exe, ["bench 5"], 300)
        b = [l for l in out if l.startswith("bench nodes ")]
        check(b, "no bench line")
        benches.append(int(b[0].split()[2]))
    check(len(set(benches)) == 1, f"bench differs between runs: {benches}")
    pos = [START_LPPN] + (a.mid or mid_positions(a.exe, a.seed))[:3]
    rng = random.Random(a.seed)
    e = Proto(a.exe)
    rid = 0
    try:
        e.option("Threads", 4)
        e.option("Hash", 256)
        for lp in [pos[0]] * 20 + [pos[1 + i % 3] for i in range(20)]:
            rid += 1
            e.position(export_game(game_of(lp)))
            lines, _ = timed_go(e, rid, "movetime 200")
            mv = bestmove(lines, rid)
            check(mv is not None and legal_on(lp, mv), f"movetime 200 #{rid}: no legal move")
        for i in range(50):
            lp = pos[i % len(pos)]
            rid += 1
            e.position(export_game(game_of(lp)))
            e.send(f"go id {rid} infinite")
            time.sleep(rng.uniform(0, 0.05))
            e.send("stop")
            lines = e.wait(lambda l: l.startswith(f"bestmove id {rid} "), 5)
            mv = bestmove(lines, rid)
            check(mv is not None and legal_on(lp, mv), f"infinite/stop #{rid}: no legal move")
        for t in (1, 4, 2, 4):
            e.option("Threads", t)
            rid += 1
            e.position(export_game(Game()))
            lines, _ = timed_go(e, rid, "movetime 100")
            check(bestmove(lines, rid) is not None, f"Threads {t}: no move")
        rid += 1
        e.position(export_game(Game()))
        e.send(f"go id {rid} infinite")
        time.sleep(0.3)
    finally:
        code, secs = e.close()
    check(code == 0 and secs <= 2, f"quit while searching: exit {code} after {secs:.1f}s")
    return f"bench {benches[0]}, {rid} searches"


# ------------------------------------------------------------------ tests: pre-NNUE plan P0 (reports/2026-12-01_pre_nnue_plan.md)

def t_f14(a):
    """F-14 / P0.1: UBSan build must not report signed overflow in move ordering (search 500 ms)."""
    import os
    asan = pathlib.Path(a.asan_exe)
    check(asan.exists(), f"ASan build missing: {asan} (tools\\build.bat asan)")
    env = dict(os.environ)
    env["PATH"] = a.clang_rt + os.pathsep + env["PATH"]
    text = "x\nsearch 500\nquit\n"
    p = subprocess.run([str(asan)], input=text, capture_output=True, text=True, timeout=120, env=env)
    check(p.returncode == 0, f"ASan search exit {p.returncode}: {(p.stderr or p.stdout)[:160]}")
    check("runtime error" not in p.stderr, "UBSan runtime error")
    return "ASan+UBSan search 500 clean"


def t_f15(a):
    """F-15 / P0.1: position / setoption / newgame sent during 'go infinite' must not wedge the engine."""
    for cmd in ("position", "setoption name Hash value 16", "newgame"):
        e = Proto(a.exe)
        try:
            st = export_game(Game())
            e.position(st)
            e.send("go id 1 infinite")
            time.sleep(0.2)
            e.send("position state64 " + enc(st) if cmd == "position" else cmd)
            time.sleep(0.3)
            e.send("stop")
            e.wait(lambda l: l.startswith("bestmove id 1 "), 5)
        finally:
            code, secs = e.close(2)
        check(code == 0, f"'{cmd.split()[0]}': quit exit {code} after {secs:.1f}s")
    return "3 commands during go infinite: bestmove + quit ok"


def t_k02(a):
    """K-02 / P0.2: a second 'go' while searching must not wedge the engine (previous search is stopped)."""
    e = Proto(a.exe)
    try:
        e.position(export_game(Game()))
        e.send("go id 1 infinite")
        time.sleep(0.2)
        e.send("go id 2 movetime 100")
        e.wait(lambda l: l.startswith("bestmove id 1 "), 3)
        e.wait(lambda l: l.startswith("bestmove id 2 "), 3)
    finally:
        code, _ = e.close(2)
    check(code == 0, f"quit exit {code}")
    return "go during go: both bestmoves, quit ok"


def t_k04(a):
    """K-04 / P0.2: 'go' with only the opponent's clock (or none) must still end (default movetime 1000)."""
    e = Proto(a.exe)
    try:
        e.position(export_game(Game()))  # CAM to move
        t0 = time.perf_counter()
        e.send("go id 1 xanhtime 5000")
        e.wait(lambda l: l.startswith("bestmove id 1 "), 3)
        dt = time.perf_counter() - t0
        t0 = time.perf_counter()
        e.send("go id 2")
        e.wait(lambda l: l.startswith("bestmove id 2 "), 3)
        dt2 = time.perf_counter() - t0
    finally:
        e.close()
    return f"no own clock: bestmove after {dt:.2f}s / {dt2:.2f}s"


def t_k03(a):
    """K-03 / P0.3: a rejected 'position' leaves the previous root and repetition history untouched."""
    e = Proto(a.exe)
    try:
        g = Game()
        st = export_game(g)
        check(e.position(st).startswith("positionok"), "good position rejected")
        e.send("histsize")
        before = e.wait(lambda l: l.startswith("histsize"), 3)[-1]
        bad = json.loads(json.dumps(st))
        bad["repetition"]["entries"][0]["position"] = {"board": []}
        r = e.position(bad)
        check(r.startswith("error"), f"bad history accepted: {r[:40]}")
        e.send("histsize")
        after = e.wait(lambda l: l.startswith("histsize"), 3)[-1]
    finally:
        e.close()
    check(before == after, f"history changed by a rejected position: {before} -> {after}")
    return before


def t_k15(a):
    """K-15 / P0.4: malformed option values are rejected, not read as 0."""
    e = Proto(a.exe)
    try:
        for name in ("MoveOverhead", "Threads"):
            e.send(f"setoption name {name} value abc")
            r = e.wait(lambda l: l.startswith("optionok") or l.startswith("error"), 5)[-1]
            check(r.startswith("error"), f"{name}=abc accepted: {r[:60]}")
        e.send("isready")
        e.wait(lambda l: l == "readyok", 3)
    finally:
        e.close()
    return "abc rejected"


def t_k12(a):
    """K-12 / P0.6: selfcheck reports the largest move list seen (must stay well below 4096)."""
    rc, out = dev(a.exe, ["selfcheck 300 7 200"], 300)
    check(rc == 0, f"selfcheck exit {rc}")
    line = [l for l in out if l.startswith("OK ")]
    check(line and "maxmoves=" in line[0], "no maxmoves= in selfcheck output")
    mm = int(line[0].split("maxmoves=")[1].split()[0])
    check(mm < 3000, f"maxmoves {mm}")
    return f"maxmoves={mm}"


def t_k14(a):
    """K-14 / P0.7: handshake names the version; OwnBook default is 0 (no book yet)."""
    p = subprocess.run([a.exe], input="clp 1\nquit\n", capture_output=True, text=True, timeout=20)
    names = [l for l in p.stdout.splitlines() if l.startswith("id name ")]
    check(names and re.match(r"id name Kijin v\d+-\d+", names[0]), f"id line: {names[:1]}")
    ob = [l for l in p.stdout.splitlines() if l.startswith("option name OwnBook")]
    check(ob and "default 0" in ob[0], f"OwnBook line: {ob[:1]}")
    return names[0]


def t_p4sym(a):
    """P4: the evaluation is invariant under a left-right mirror (columns reversed, facing 1 <-> 3)."""
    rc, out = dev(a.exe, [f"evalsym 2000 {a.seed} 150"], 300)
    check(rc == 0, f"evalsym exit {rc}: {[l for l in out if 'ASYM' in l or 'FAIL' in l][:2]}")
    line = [l for l in out if l.startswith("evalsym ")]
    check(line and "asymmetric=0" in line[0], f"evalsym: {line[:1]}")
    return line[0]


def t_p5bin(a):
    """P5: clpbin1 pack -> unpack round trip in C++, and the Python reader (tools/clpbin.py) agrees."""
    import tempfile
    sys.path.insert(0, str(ROOT / "tools"))
    import clpbin
    _, out = dev(a.exe, [f"randpos 400 {a.seed} 120"], 300)
    lp = [l for l in out if l.startswith("lppn1")]
    check(len(lp) >= 300, f"only {len(lp)} positions")
    # a legal best move for the first 100 positions, taken from the engine's own move list
    cmds = []
    for l in lp[:100]:
        cmds += [f"lppn {l}", "moves"]
    _, mv = dev(a.exe, cmds, 300)
    tuples, cur = [], None
    for l in mv:
        if l.startswith("end "):
            tuples.append(cur)
            cur = None
        elif not l.startswith("error") and cur is None:
            cur = l
    check(len(tuples) == 100, f"{len(tuples)} move lists")
    with tempfile.TemporaryDirectory() as d:
        txt, binf, back = str(pathlib.Path(d) / "in.txt"), str(pathlib.Path(d) / "p.bin"), str(pathlib.Path(d) / "back.txt")
        lines = []
        for i, l in enumerate(lp):
            best = tuples[i] if i < 100 and tuples[i] else "none"
            lines.append(f"{l}|{(i * 37) % 900 - 450}|{i % 3 - 1}|{l.split()[-1]}|{best}")
        open(txt, "w", encoding="utf8").write("\n".join(lines) + "\n")
        rc, o = dev(a.exe, [f"bincheck {txt}", f"pack {txt} {binf}", f"unpack {binf} {back}"], 300)
        check(rc == 0 and not [x for x in o if x.startswith("FAIL") or (x.startswith("error") and x != "error unknown command")], f"C++ side: {o[-4:]}")
        check(any(x.startswith("pack records ") and f"records {len(lp)} " in x for x in o), f"pack count: {o}")
        got = open(back, encoding="utf8").read().splitlines()
        check(len(got) == len(lp), f"{len(got)} unpacked lines")
        for i, (g, w) in enumerate(zip(got, lines)):
            check(g == w, f"line {i}: {g[:70]} != {w[:70]}")
        recs = list(clpbin.records(open(binf, "rb").read()))
        check(len(recs) == len(lp), f"python reader found {len(recs)}")
        for i, r in enumerate(recs):
            w = lines[i].split("|")
            check(r["lppn"] == w[0] and r["score"] == int(w[1]) and r["result"] == int(w[2]) and r["ply"] == int(w[3]),
                  f"python record {i} differs: {r['lppn'][:60]}")
            check((r["move"] != 0) == (w[4] != "none"), f"python move {i}")
        size = pathlib.Path(binf).stat().st_size
    return f"{len(lp)} records, {size / len(lp):.0f} bytes/record"


def t_p6acc(a):
    """P6: the incremental evaluator (EvalAcc fed by Position::make deltas) equals evaluate() after every move/undo."""
    tot = 0
    for s in (a.seed, a.seed + 1, a.seed + 2):
        rc, out = dev(a.exe, [f"acccheck 2000 {s} 120"], 600)
        check(rc == 0 and "ACCMISMATCH" not in "".join(out), f"acccheck seed {s}: exit {rc} {[l for l in out if 'ACC' in l][:2]}")
        line = [l for l in out if l.startswith("acccheck ")]
        check(line and "mismatches=0" in line[0], f"acccheck: {line[:1]}")
        tot += int(line[0].split("nodes=")[1].split()[0])
    return f"{tot} nodes, 0 mismatches"


TESTS = [("f01", t_f01), ("f02", t_f02), ("f03", t_f03), ("f04", t_f04), ("f06", t_f06), ("f07", t_f07),
         ("f08", t_f08), ("f09", t_f09), ("f10", t_f10), ("f14", t_f14), ("f15", t_f15), ("k02", t_k02),
         ("k03", t_k03), ("k04", t_k04), ("k12", t_k12), ("k14", t_k14), ("k15", t_k15), ("p4sym", t_p4sym), ("p5bin", t_p5bin), ("p6acc", t_p6acc),
         ("b3", t_b3), ("b4", t_b4), ("b5", t_b5), ("b6", t_b6), ("b8", t_b8)]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", default=str(ROOT / "Kijinengine" / "build" / "build-clang" / "kijin.exe"))
    ap.add_argument("--only", default="")
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--positions", help="mid-game LPPN file for B6/B8")
    ap.add_argument("--tools-root", default=str(ROOT))
    ap.add_argument("--asan-exe", default=str(ROOT / "Kijinengine" / "build" / "build-asan" / "kijin.exe"))
    ap.add_argument("--clang-rt", default=r"C:\Program Files\LLVM\lib\clang\23\lib\windows")
    a = ap.parse_args()
    a.exe = str(pathlib.Path(a.exe).resolve())
    a.mid = None
    if a.positions:
        a.mid = [l.strip() for l in pathlib.Path(a.positions).read_text(encoding="utf8").splitlines() if l.startswith("lppn1")]
    only = {x.strip() for x in a.only.split(",") if x.strip()}
    rows, t_all = [], time.perf_counter()
    for name, fn in TESTS:
        if only and name not in only:
            continue
        t0 = time.perf_counter()
        try:
            detail = fn(a)
            ok = True
        except Fail as ex:
            ok, detail = False, str(ex)
        except Exception as ex:  # harness problems are failures too, reported with their type
            ok, detail = False, f"{type(ex).__name__}: {ex}"
        rows.append((name, ok, time.perf_counter() - t0, detail))
        print(f"{name:4s} {'PASS' if ok else 'FAIL'} {rows[-1][2]:7.1f}s  {detail}", flush=True)
    failed = [r for r in rows if not r[1]]
    print(f"\n{len(rows) - len(failed)}/{len(rows)} PASS, {time.perf_counter() - t_all:.0f}s total, exe {a.exe}")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
