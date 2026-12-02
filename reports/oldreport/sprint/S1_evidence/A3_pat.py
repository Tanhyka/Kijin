"""Evaluator A3 row R4.3 (PAT): find PAT terminals among game ends of engine random walks, confirm with the GUI
referee, then check that the side delivering PAT sees a win (mate score) from the parent position.
Usage: A3_pat.py <clang exe abs> <seed> <n positions>"""
import importlib.util, pathlib, sys
root = pathlib.Path(__file__).resolve().parents[3]
spec = importlib.util.spec_from_file_location("rc", str(root / "tools" / "run_checks.py"))
rc = importlib.util.module_from_spec(spec); spec.loader.exec_module(rc)
from engine import rules

exe, seed, n = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
_, out = rc.dev(exe, [f"randpos {n} {seed} 400"], 900)
P = [l for l in out if l.startswith("lppn1")]
ends = [i for i in range(len(P)) if i == len(P) - 1 or int(P[i + 1].split()[-1]) <= int(P[i].split()[-1])]
_, out = rc.dev(exe, sum(([f"lppn {P[i]}", "moves"] for i in ends), []), 900)
st = [l for l in out if l.startswith("end ")]
pats, mates = [], 0
for i, e in zip(ends, st):
    if e.split()[1] == "0":
        if e.split("check=")[1].strip() in ("0", "false"):
            pats.append(i)
        else:
            mates += 1
print(f"positions={len(P)} game ends={len(ends)} mates={mates} PAT={len(pats)}", flush=True)
ok = True
for i in pats[:10]:
    g = rc.game_of(P[i])
    gui = rules.legal_moves(g.board, g.current) == [] and not g.in_check()
    _, o = rc.dev(exe, [f"lppn {P[i]}", "search 100"], 60)
    best = [x for x in o if x.startswith("best")]
    print(f"PAT {P[i]}  GUI no-move-and-not-in-check={gui}  dev search -> {best}", flush=True)
    ok &= gui and bool(best)
# parent search: previous emitted position of the same game, if it is the direct parent
par = 0
for i in pats[:10]:
    if i == 0 or int(P[i - 1].split()[-1]) != int(P[i].split()[-1]) - 1:
        continue
    q = P[i - 1]
    _, o = rc.dev(exe, [f"lppn {q}", "moves"], 60)
    tuples = [x for x in o if not x.startswith(("end", "error", "lppn1"))]
    cmds = []
    for t in tuples:
        cmds += [f"lppn {q}", f"child {t}", "print"]
    _, o = rc.dev(exe, cmds, 120)
    kids = [x for x in o if x.startswith("lppn1")]
    hit = [t for t, k in zip(tuples, kids) if k.split()[:5] == P[i].split()[:5]]
    if not hit:
        continue
    par += 1
    _, o = rc.dev(exe, [f"lppn {q}", "search 300"], 60)
    d = [x for x in o if x.startswith("depth")]
    sc = int(d[-1].split()[3]) if d else None
    print(f"parent {q}  move to PAT {hit[0]}  root score {sc}  {[x for x in o if x.startswith('best')]}", flush=True)
    ok &= sc is not None and sc > 30000
print("RESULT", "XAC NHAN" if ok and pats else "SAI/KHONG DU MAU", f"PAT={len(pats)} parents_checked={par}")
