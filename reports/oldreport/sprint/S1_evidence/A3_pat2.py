"""Evaluator A3 row R4.3 (PAT), constructed positions: lone XANH king + CAM king + 1-3 random CAM pieces,
XANH to move. Keep positions where the engine lists 0 legal moves and no check; confirm with the GUI referee;
then for a CAM-to-move parent (same board, a CAM piece one step away is not needed): check search on the PAT
position and protocol handling of the parent built by the GUI (a CAM move that produces the PAT).
Usage: A3_pat2.py <clang exe abs> <seed> <n>"""
import importlib.util, pathlib, random, sys
root = pathlib.Path(__file__).resolve().parents[3]
spec = importlib.util.spec_from_file_location("rc", str(root / "tools" / "run_checks.py"))
rc = importlib.util.module_from_spec(spec); spec.loader.exec_module(rc)
from engine import rules
from engine.lppn import to_lppn

exe, seed, n = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
rng = random.Random(seed)


def lppn_of(b, turn):
    rows = []
    for r in range(9):
        s, e = "", 0
        for c in range(9):
            if b[r][c] is None:
                e += 1
            else:
                if e: s += str(e); e = 0
                s += b[r][c]
        if e: s += str(e)
        rows.append(s)
    return f"lppn1 {'/'.join(rows)} {turn} -/- -/- 60"


cands = []
for _ in range(n):
    b = [[None] * 9 for _ in range(9)]
    kr, kc = rng.choice([(0, 0), (0, 8), (8, 0), (8, 8), (0, rng.randrange(9)), (rng.randrange(9), 0)])
    b[kr][kc] = "v0"
    while True:
        r, c = rng.randrange(9), rng.randrange(9)
        if max(abs(r - kr), abs(c - kc)) >= 2 and b[r][c] is None:
            b[r][c] = "V" + str(rng.randrange(4)); break
    for _ in range(rng.randrange(1, 4)):
        r, c = rng.randrange(9), rng.randrange(9)
        if b[r][c] is None:
            b[r][c] = rng.choice("TSKXLPB") + str(rng.randrange(4))
    cands.append(lppn_of(b, "x"))
_, out = rc.dev(exe, sum(([f"lppn {l}", "moves"] for l in cands), []), 900)
# pair each candidate with its "end" line; rejected LPPNs print "error" and their moves come from the previous position
res, i, cur_err = [], 0, False
k = 0
for l in out:
    if l.startswith("error") and l != "error unknown command":
        cur_err = True
    elif l.startswith("end "):
        res.append((cands[k], cur_err, l)); k += 1; cur_err = False
pats = [c for c, err, e in res if not err and e.split()[1] == "0" and e.split("check=")[1].strip() in ("0", "false")]
print(f"candidates={len(cands)} accepted={sum(not e for _, e, _ in res)} engine PAT={len(pats)}", flush=True)
ok, shown, parents = True, 0, 0
for p in pats[:200]:
    g = rc.game_of(p)
    gui = rules.legal_moves(g.board, g.current) == [] and not g.in_check()
    if not gui:
        print("DISAGREE (engine PAT, GUI not):", p); ok = False; continue
    if shown < 5:
        _, o = rc.dev(exe, [f"lppn {p}", "search 100"], 60)
        print(f"PAT {p}  GUI confirms  dev search -> {[x for x in o if x.startswith('best')]}", flush=True)
        shown += 1
    # parent: CAM to move, undo by moving one CAM non-king piece to a neighbouring empty square, then the GUI must
    # list the move back to p; the engine must score the parent as a win (mate score).
    if parents < 3:
        f = p.split()
        q = f"lppn1 {f[1]} c -/- -/- 59"
        gq = rc.game_of(q)
        for mv in rules.legal_moves(gq.board, gq.current):
            bb = gq.board.clone(); rules.apply_move(bb, gq.current, mv)
            child = to_lppn(bb, rules.other(gq.current), ply=60)
            gc = rc.game_of(child)
            if not gc.in_check() and rules.legal_moves(gc.board, gc.current) == []:
                _, o = rc.dev(exe, [f"lppn {q}", "search 300"], 60)
                d = [x for x in o if x.startswith("depth")]
                sc = int(d[-1].split()[3]) if d else None
                print(f"parent {q}: GUI has a PAT-giving move; engine root score {sc} {[x for x in o if x.startswith('best')]}", flush=True)
                ok &= sc is not None and sc > 30000
                parents += 1
                break
print("RESULT", "XAC NHAN" if ok and pats and parents else "SAI/KHONG DU MAU", f"PAT={len(pats)} parents={parents}")
