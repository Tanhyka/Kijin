"""Evaluator A3: runnable checks for the 8 sampled coverage rows (sample seed 997000).
Usage: A3_checks.py <clang exe abs> <asan exe abs> <seed>"""
import importlib.util, pathlib, re, sys, time, os, subprocess
root = pathlib.Path(__file__).resolve().parents[3]
spec = importlib.util.spec_from_file_location("rc", str(root / "tools" / "run_checks.py"))
rc = importlib.util.module_from_spec(spec); spec.loader.exec_module(rc)
from engine.lppn import normalize_lppn
from engine.protocol import position as wire_position
from engine.game import _position_hash
from engine import rules

exe, asan, seed = sys.argv[1], sys.argv[2], int(sys.argv[3])
only = set(sys.argv[4].split(",")) if len(sys.argv) > 4 else None
res = {}


def want(row):
    return only is None or row in only


def report(row, ok, detail):
    res[row] = ok
    print(f"[{row}] {'XAC NHAN' if ok else 'SAI'}: {detail}", flush=True)


NOCHK = ("0", "false")
_, out = rc.dev(exe, [f"randpos 3000 {seed} 200"], 300)
P = [l for l in out if l.startswith("lppn1")]
print("randpos positions:", len(P), flush=True)

# R3.1 LPPN round trip
if want("R3.1"):
    _, out = rc.dev(exe, sum(([f"lppn {l}", "print"] for l in P[:1500]), []), 300)
    pr = [l for l in out if l.startswith("lppn1")]
    bad = sum(a != b for a, b in zip(P[:1500], pr)) + abs(len(pr) - 1500)
    badg = sum(normalize_lppn(l) != l for l in P[:1500])
    report("R3.1", bad == 0 and badg == 0, f"1500 positions: engine lppn->print mismatches={bad}, GUI normalize_lppn mismatches={badg}")

# legal move lists for every position
_, out = rc.dev(exe, sum(([f"lppn {l}", "moves"] for l in P), []), 600)
info, cur = [], []
for l in out:
    if l.startswith("end "):
        info.append((int(l.split()[1]), l.split("check=")[1].strip(), cur)); cur = []
    elif l.startswith("error") or l.startswith("lppn1"):
        continue
    else:
        cur.append(l)
assert len(info) == len(P), (len(info), len(P))

# R4.3 PAT
if want("R4.3"):
    pats = [P[i] for i, (n, c, _) in enumerate(info) if n == 0 and c in NOCHK]
    ok_ref = 0
    for l in pats:
        g = rc.game_of(l)
        if rules.legal_moves(g.board, g.current) == [] and not g.in_check():
            ok_ref += 1
    srch = []
    for l in pats[:5]:
        _, o = rc.dev(exe, [f"lppn {l}", "search 100"], 60)
        srch.append([x for x in o if x.startswith("best")])
    pat_in1 = []
    for i in range(1, len(P)):
        if len(pat_in1) >= 3:
            break
        n, c, _ = info[i]
        if n == 0 and c in NOCHK and info[i - 1][0] > 0:
            q = P[i - 1]
            cmds = []
            for t in info[i - 1][2]:
                cmds += [f"lppn {q}", f"child {t}", "moves"]
            _, o = rc.dev(exe, cmds, 120)
            ends = [x for x in o if x.startswith("end ")]
            for t, e in zip(info[i - 1][2], ends):
                if e.split()[1] == "0" and e.split("check=")[1].strip() in NOCHK:
                    pat_in1.append((q, t)); break
    wins = []
    for q, t in pat_in1:
        _, o = rc.dev(exe, [f"lppn {q}", "search 300"], 60)
        d = [x for x in o if x.startswith("depth")]
        wins.append((t, int(d[-1].split()[3]) if d else None))
    okpat = (len(pats) > 0 and ok_ref == len(pats) and all(s and s[0].startswith("best") for s in srch)
             and all(sc is not None and sc > 30000 for _, sc in wins))
    report("R4.3", okpat, f"PAT terminals={len(pats)} (GUI confirms {ok_ref}); dev search on PAT -> {srch[:3]}; "
                          f"PAT-in-1 parents found={len(pat_in1)}, root scores={wins} (win = mate score > 30000)")

# R4.6 the only legal move is a 3rd repetition -> Dieu 5 draw
if want("R4.6"):
    singles = [P[i] for i, (n, c, _) in enumerate(info) if n == 1][:5]
    r46 = []
    for q in singles:
        g = rc.game_of(q)
        lm = rules.legal_moves(g.board, g.current)
        if len(lm) != 1:
            r46.append(("GUI moves", len(lm))); continue
        st = rc.export_game(g)
        child = g.board.clone(); rules.apply_move(child, g.current, lm[0])
        nxt = rules.other(g.current)
        st["repetition"]["entries"].append({"position": wire_position(child, nxt), "count": 2})
        g2 = rc.game_of(q); g2.pos_counts[_position_hash(child, nxt)] += 2
        g2.make_move(lm[0]); gui = g2.result
        e = rc.Proto(exe)
        try:
            r = e.position(st)
            e.send("go id 1 depth 5")
            lines = e.wait(lambda l: l.startswith("bestmove id 1 "), 30)
        finally:
            e.close()
        scores = [rc.dec(l.split()[4])["score"] for l in lines if l.startswith("info id 1 info64 ")]
        mv = rc.bestmove(lines, 1)
        r46.append((r[:10], gui, scores[-1:], mv is not None and rc.legal_on(q, mv)))
    ok46 = len(r46) >= 1 and all(len(x) == 4 and x[0].startswith("positionok") and "Hoa" in (x[1] or "") and x[3]
                                 and x[2] and x[2][0]["kind"] == "cp" and x[2][0]["value"] == 0 for x in r46)
    report("R4.6", ok46, f"{len(r46)} single-move positions, (positionok, GUI result, engine last score, legal move): {r46}")

# R1.5 pre-game phase
if want("R1.5"):
    pre = sum(1 for l in P if l.split()[3] != "-/-")
    p = subprocess.run([sys.executable, "-I", str(root / "tools" / "audit_rules.py"), exe, "--random", "300", "--maxply", "6",
                        "--seed", str(seed), "--cpp", str(root / "build-ref" / "clp_core_check.exe")],
                       capture_output=True, text=True, timeout=1200, cwd=str(root))
    tail = p.stdout.strip().splitlines()[-4:]
    fails = re.search(r"failures=(\d+)", p.stdout)
    report("R1.5", p.returncode == 0 and fails is not None and fails.group(1) == "0",
           f"audit_rules --random 300 --maxply 6 --seed {seed} --cpp: rc={p.returncode} {tail}")

# R5.4 see/see_rec restore (indirect, runnable)
if want("R5.4"):
    env = dict(os.environ); env["PATH"] = r"C:\Program Files\LLVM\lib\clang\23\lib\windows;" + env["PATH"]
    mids = [l for l in P if int(l.split()[-1]) > 30][:3]
    cmds = []
    for l in mids:
        cmds += [f"lppn {l}", "key", "search 500", "print", "key"]
    pp = subprocess.run([asan], input="x\n" + "\n".join(cmds) + "\nquit\n", capture_output=True, text=True, timeout=300, env=env)
    o = pp.stdout.splitlines(); errtxt = pp.stderr
    keys = [l for l in o if l.startswith("key ")]; prints = [l for l in o if l.startswith("lppn1")]
    same = prints == mids and len(keys) == 6 and all(keys[2 * i] == keys[2 * i + 1] and keys[2 * i].split()[1] == keys[2 * i].split()[3] for i in range(3))
    b = []
    for _ in range(2):
        _, ob = rc.dev(exe, ["bench 5"], 120)
        b.append([x for x in ob if x.startswith("bench nodes")][0].split()[2])
    san = ("AddressSanitizer" in errtxt) or ("runtime error" in errtxt)
    report("R5.4", pp.returncode == 0 and not san and same and b[0] == b[1] == "1373505",
           f"asan exit={pp.returncode}, sanitizer report={san}, position+key unchanged after search={same}, bench5 x2={b}")

# R8.1 eval_features <-> EVW <-> NAMES
if want("R8.1"):
    src = (root / "engine" / "src" / "eval.cpp").read_text(encoding="utf8")
    body = src[src.index("int EVW[EVAL_NW] = {"):]
    body = body[body.index("{") + 1: body.index("};")]
    body = re.sub(r"//[^\n]*", "", body)
    w = [int(x) for x in re.findall(r"-?\d+", body)]
    tsrc = (root / "tools" / "tune_hce.py").read_text(encoding="utf8")
    i0 = tsrc.index("NAMES = ")
    ns = {}
    exec(tsrc[i0: tsrc.index("\n\n", i0)], ns)
    NAMES = ns["NAMES"]
    tmp = pathlib.Path(__file__).with_name("A3_features_in.txt"); outp = pathlib.Path(__file__).with_name("A3_features_out.txt")
    probe = "lppn1 X2K2S2T2V2T2S2K2X2/3P25/B2B2B2B2B2B2B2B2B2/9/9/9/b0b0b0b0b0b0b0b0b0/7l01/x0k0s0t0v0t0s0k0x0 c L/P -/- 2"
    lines = [probe] + [l for l in P if l.split()[3] == "-/-"][:300]
    tmp.write_text("".join(f"{l}|0|0\n" for l in lines), encoding="utf8")
    if outp.exists():
        outp.unlink()
    rc.dev(exe, [f"features {tmp} {outp}"], 120)
    rows = [r.split() for r in outp.read_text().splitlines()]
    widths = {len(r) for r in rows}
    first = rows[0][2:]
    iL, iP = NAMES.index("res_L"), NAMES.index("res_P")
    ok81 = len(w) == 101 and len(NAMES) == 101 and widths == {103} and first[iL] == "1" and first[iP] == "-1"
    report("R8.1", ok81, f"EVW={len(w)} NAMES={len(NAMES)} rows={len(rows)} widths={widths} (2+101); probe 'c L/P': "
                         f"res_L(idx {iL})={first[iL]} res_P(idx {iP})={first[iP]} (expect 1/-1)")

# R7.1 movetime / R7.2 clocks
if want("R7.1") or want("R7.2"):
    mids5 = [rc.START_LPPN] + [l.strip() for l in open(pathlib.Path(__file__).with_name("B6_positions_727448.lppn"), encoding="utf8") if l.startswith("lppn1")]
    xpos = [l for l in mids5 if l.split()[2] == "x"][0]
    cpos = [l for l in mids5 if l.split()[2] == "c" and l != rc.START_LPPN][0]
    v71, v72, log71, log72 = [], [], [], []
    for th in (1, 4):
        e = rc.Proto(exe); e.option("Threads", th); e.option("Hash", 64); rid = 0
        try:
            for lp in mids5:
                for mt in (50, 150, 500, 1000):
                    rid += 1; e.position(rc.export_game(rc.game_of(lp)))
                    t0 = time.perf_counter(); e.send(f"go id {rid} movetime {mt}")
                    ls = e.wait(lambda l: l.startswith(f"bestmove id {rid} "), 10); ms = (time.perf_counter() - t0) * 1000
                    mv = rc.bestmove(ls, rid); ok = mv is not None and rc.legal_on(lp, mv) and ms <= mt + 30
                    log71.append((mt, ms))
                    if not ok:
                        v71.append(f"T{th} movetime {mt}: {ms:.0f} ms legal={mv is not None}")
            cases = [(xpos, "camtime 600000 xanhtime 0 camperiod 0 xanhperiod 300", 330, "xanh own byoyomi 300"),
                     (cpos, "camtime 0 xanhtime 600000 camperiod 300 xanhperiod 0", 330, "cam own byoyomi 300"),
                     (xpos, "camtime 600000 xanhtime 1000 caminc 0 xanhinc 500", 1500, "xanh 1 s + inc 0.5"),
                     (cpos, "camtime 1000 xanhtime 600000 caminc 500 xanhinc 0", 1500, "cam 1 s + inc 0.5"),
                     (cpos, "camtime 2000 xanhtime 2000", 2000, "sudden death 2 s"),
                     (xpos, "camtime 6000 xanhtime 6000 camperiod 400 xanhperiod 400", 6400, "6 s + 0.4 b")]
            for lp, args, lim, name in cases:
                for _ in range(2):
                    rid += 1; e.position(rc.export_game(rc.game_of(lp)))
                    t0 = time.perf_counter(); e.send(f"go id {rid} {args}")
                    ls = e.wait(lambda l: l.startswith(f"bestmove id {rid} "), 15); ms = (time.perf_counter() - t0) * 1000
                    mv = rc.bestmove(ls, rid); ok = mv is not None and rc.legal_on(lp, mv) and ms <= lim
                    log72.append(f"T{th} {name}: {ms:.0f}/{lim}")
                    if not ok:
                        v72.append(f"T{th} {name}: {ms:.0f} ms > {lim} or illegal")
        finally:
            e.close()
    mx = {mt: max(ms for m, ms in log71 if m == mt) for mt in (50, 150, 500, 1000)}
    report("R7.1", not v71, f"{len(log71)} searches movetime 50/150/500/1000 x 5 positions x T1/T4 (limit movetime+30 ms, legal move); "
                            f"violations={v71}; max ms per movetime={ {k: round(v) for k, v in mx.items()} }")
    report("R7.2", not v72, f"{len(log72)} searches; violations={v72}; " + "; ".join(log72))

print("SUMMARY", res, f"{sum(res.values())}/{len(res)}")
