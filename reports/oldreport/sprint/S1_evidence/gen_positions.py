"""Evaluator: pick 4 mid-game positions (ply >= 16, not terminal) for B6/B8.
Usage: gen_positions.py <exe abs path> <seed> <out>"""
import importlib.util, pathlib, random, sys
root = pathlib.Path(__file__).resolve().parents[3]
spec = importlib.util.spec_from_file_location("rc", str(root / "tools" / "run_checks.py"))
rc = importlib.util.module_from_spec(spec); spec.loader.exec_module(rc)
seed = int(sys.argv[2])
_, out = rc.dev(sys.argv[1], [f"randpos 200 {seed} 120"], 300)
good = []
for l in out:
    if not l.startswith("lppn1") or int(l.split()[-1]) < 16:
        continue
    try:
        if rc.game_of(l).result is None and rc.export_game(rc.game_of(l)):
            good.append(l)
    except Exception:
        pass
pos = random.Random(seed).sample(good, 4)
pathlib.Path(sys.argv[3]).write_text("\n".join(pos) + "\n", encoding="utf8")
print(len(good), "candidates"); print("\n".join(pos))
