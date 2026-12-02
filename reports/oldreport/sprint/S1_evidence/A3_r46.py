"""Evaluator A3 row R4.6: the only legal move makes a 3rd occurrence -> GUI rules it a draw (Dieu 5, Thien Nhat Hoa);
the engine must accept the state, play that move and score it 0. Positions are constructed (lone XANH king + CAM
pieces, XANH to move) and kept when the engine lists exactly one legal move.
Usage: A3_r46.py <clang exe abs> <seed> <n>"""
import importlib.util, pathlib, random, sys
root = pathlib.Path(__file__).resolve().parents[3]
spec = importlib.util.spec_from_file_location("rc", str(root / "tools" / "run_checks.py"))
rc = importlib.util.module_from_spec(spec); spec.loader.exec_module(rc)
from engine import rules
from engine.protocol import position as wire_position
from engine.game import _position_hash
spec2 = importlib.util.spec_from_file_location("p2", str(pathlib.Path(__file__).with_name("A3_pat2.py")))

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
ends = [l for l in out if l.startswith("end ")]
singles = [c for c, e in zip(cands, ends) if e.split()[1] == "1"]
print(f"candidates={len(cands)} single-move positions={len(singles)}", flush=True)
rows, ok = [], True
for q in singles[:5]:
    g = rc.game_of(q)
    lm = rules.legal_moves(g.board, g.current)
    if len(lm) != 1:
        print("GUI disagrees on move count:", q, len(lm)); ok = False; continue
    st = rc.export_game(g)
    child = g.board.clone(); rules.apply_move(child, g.current, lm[0])
    nxt = rules.other(g.current)
    st["repetition"]["entries"].append({"position": wire_position(child, nxt), "count": 2})
    g2 = rc.game_of(q); g2.pos_counts[_position_hash(child, nxt)] += 2
    g2.make_move(lm[0]); gui = g2.result or ""
    e = rc.Proto(exe)
    try:
        r = e.position(st)
        e.send("go id 1 depth 5")
        lines = e.wait(lambda l: l.startswith("bestmove id 1 "), 30)
    finally:
        e.close()
    scores = [rc.dec(l.split()[4])["score"] for l in lines if l.startswith("info id 1 info64 ")]
    mv = rc.bestmove(lines, 1)
    legal = mv is not None and rc.legal_on(q, mv)
    good = r.startswith("positionok") and "Hoa" in gui and legal and scores and scores[-1]["kind"] == "cp" and scores[-1]["value"] == 0
    ok &= bool(good)
    print(f"{q}: {r[:10]} GUI='{gui}' engine last score={scores[-1:]} legal={legal} -> {'ok' if good else 'WRONG'}", flush=True)
print("RESULT", "XAC NHAN" if ok and singles else "SAI/KHONG DU MAU", f"checked={min(5, len(singles))}")
