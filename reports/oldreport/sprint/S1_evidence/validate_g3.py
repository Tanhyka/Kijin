"""G3 validation of a match.py summary.json (reason strings of match.py @cf68e29:
'<A|B> crash/no reply: ..', '<A|B> timeout ..', '<A|B> returned no move', '<A|B> illegal move ..',
'startup failure: ..').
Usage: py -3.12 -I validate_g3.py <summary.json> [allowed_ms]"""
import json, sys, collections

s = json.load(open(sys.argv[1], encoding="utf-8"))
allowed = float(sys.argv[2]) if len(sys.argv) > 2 else None
det = s["games_detail"]
INC = ("crash", "no reply", "timeout", "illegal", "returned no move")
print(f"games={s['games']} detail={len(det)} W-L-D={s['wins']}-{s['losses']}-{s['draws']} "
      f"score={s['score']} elo={s['elo']} ci95={s['elo_ci95']} los={s['los']}")
print(f"timeouts={s['timeouts']} illegal={s['illegal']} crashes={s['crashes']} pentanomial={s['pentanomial']}")
startup = [i for i, g in enumerate(det) if str(g["reason"]).startswith("startup failure")]
zero = [i for i, g in enumerate(det) if not g.get("plies")]
inc_a = [(i, g["reason"]) for i, g in enumerate(det) if str(g["reason"]).startswith("A ") and any(k in g["reason"] for k in INC)]
inc_b = [(i, g["reason"]) for i, g in enumerate(det) if str(g["reason"]).startswith("B ") and any(k in g["reason"] for k in INC)]
print("startup_failure:", startup)
print("plies==0:", zero)
print("incidents side A (Kijin):", inc_a)
print("incidents side B (Homei):", inc_b)
mA = max(g["max_ms"]["A"] for g in det if g.get("max_ms"))
mB = max(g["max_ms"]["B"] for g in det if g.get("max_ms"))
print(f"max_ms A={mA:.1f} B={mB:.1f}" + (f"  max(A-allowed)={mA - allowed:.1f} ms" if allowed else ""))
print("reasons:")
for r, c in collections.Counter(g["reason"] for g in det).most_common():
    print(f"  {c:3d}  {r}")
valid = not startup and not zero
print("G3_VALID" if valid else "G3_INVALID", f"(side-B incident games to make up: {len(inc_b)})")
