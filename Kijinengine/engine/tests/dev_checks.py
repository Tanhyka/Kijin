"""CTest entry: fast developer-command checks of a built kijin exe (no GUI referee needed).
Usage: py -3.12 -I dev_checks.py <kijin.exe>      (run by `ctest` after a build)
Checks: perft, bench signatures (bench_expected.txt), selfcheck / mate1check, evalsym, acccheck,
nnuecheck (incremental NNUE accumulator == refresh, AVX2 == scalar; random net unless kijin.nn is present)."""
import pathlib, subprocess, sys

exe = sys.argv[1]
here = pathlib.Path(__file__).resolve().parent


def dev(lines, timeout=300):
    p = subprocess.run([exe], input="x\n" + "\n".join(lines) + "\nquit\n", capture_output=True, text=True, timeout=timeout)
    return p.returncode, p.stdout


fails = []
rc, out = dev(["startpos", "perft 4"])
if "perft 4 = 26244" not in out:
    fails.append(f"perft 4: {out[-120:]}")
want = {}
for l in (here / "bench_expected.txt").read_text().splitlines():
    if l.startswith("bench "):
        _, d, n = l.split()
        want[d] = n
for d, n in want.items():
    rc, out = dev([f"bench {d}"], 600)
    got = [l for l in out.splitlines() if l.startswith("bench nodes")]
    if not got or got[0].split()[2] != n:
        fails.append(f"bench {d}: expected {n}, got {got[:1]}")
for cmd in ("selfcheck 500 1 200", "mate1check 500 2 200", "evalsym 500 3 120", "acccheck 500 4 120", "nnuecheck 20000 5 120"):
    rc, out = dev([cmd])
    if rc != 0 or "FAIL" in out or "ACCMISMATCH" in out or "ASYM" in out or "NNUEMISMATCH" in out:
        fails.append(f"{cmd}: exit {rc} {out[-160:]}")
print("dev_checks:", "FAIL" if fails else "PASS")
for f in fails:
    print(" -", f)
sys.exit(1 if fails else 0)
