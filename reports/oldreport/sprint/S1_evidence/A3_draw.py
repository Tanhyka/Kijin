"""Evaluator A3: draw sample rows from the 'đã kiểm — không lỗi' rows of the coverage table (4b)."""
import random, re, secrets, sys, pathlib
txt = pathlib.Path(sys.argv[1]).read_text(encoding="utf8")
rows = [m.group(1) for m in re.finditer(r"^\| (R\d+\.\d+) \|[^|]*\| đã kiểm — không lỗi", txt, re.M)]
seed = int(sys.argv[2]) if len(sys.argv) > 2 else secrets.randbelow(10**6)
print("population", len(rows), rows)
print("seed", seed)
rng = random.Random(seed)
s = rng.sample(rows, 8)
print("sample8", s)
groups = {r.split(".")[0] for r in s}
print("groups", sorted(groups), "has R5/R6/R7:", bool(groups & {"R5", "R6", "R7"}))
