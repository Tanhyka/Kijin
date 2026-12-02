"""Re-search positions of parsed games with Kijin dev mode (single thread: dev 'search' uses 1 thread).

Usage:
  py -3.12 -I tools/loss_engine.py traj  <parsed.json> <out.json> <ms> [--all]   # every Kijin-to-move position of losses
  py -3.12 -I tools/loss_engine.py list  <in_list.json> <out.json> <ms>          # list of {"lppn":..., ...}
Score is from the side to move; MATE = 30000 - ply.
"""
import json, pathlib, subprocess, sys, time

ROOT = pathlib.Path(__file__).resolve().parents[1]
EXE = ROOT / "release" / "Kijin_v1-8.exe"
MATE_BOUND = 29000


class K:
    def __init__(self, exe=EXE):
        self.p = subprocess.Popen([str(exe)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True,
                                  bufsize=1, cwd=str(pathlib.Path(exe).parent))

    def search(self, lppn, ms):
        self.p.stdin.write(f"lppn {lppn}\nsearch {ms}\n")
        self.p.stdin.flush()
        last, best = None, None
        while True:
            l = self.p.stdout.readline()
            if not l:
                raise RuntimeError("engine died")
            l = l.strip()
            if l.startswith("error"):
                return {"error": l}
            if l.startswith("depth "):
                last = l
            elif l.startswith("best "):
                best = l[5:]
            elif l.startswith("bench nodes"):
                break
        f = last.split() if last else []
        pv = last.split(" pv ", 1)[1] if last and " pv " in last else ""
        return {"depth": int(f[1]) if f else 0, "score": int(f[3]) if f else 0,
                "nodes": int(f[5]) if f else 0, "best": best, "pv": pv}

    def close(self):
        self.p.stdin.write("quit\n"); self.p.stdin.flush(); self.p.wait(5)


def main():
    mode, inp, out, ms = sys.argv[1], sys.argv[2], sys.argv[3], int(sys.argv[4])
    data = json.loads(pathlib.Path(inp).read_text(encoding="utf8"))
    k = K()
    t0 = time.time()
    res = []
    if mode == "traj":
        for g in data:
            if g["kijin_won"] and "--all" not in sys.argv:
                continue
            for p in g["plies"]:
                if not p["kijin"]:
                    continue
                r = k.search(p["lppn"], ms)
                r.update(file=g["file"], ply=p["ply"], played=p["move"])
                res.append(r)
            print(g["file"], len(res), f"{time.time() - t0:.0f}s", flush=True)
    else:
        for item in data:
            r = k.search(item["lppn"], ms)
            r.update({kk: v for kk, v in item.items() if kk != "lppn"})
            r["lppn"] = item["lppn"]
            res.append(r)
    k.close()
    pathlib.Path(out).write_text(json.dumps(res, ensure_ascii=False), encoding="utf8")
    print("done", len(res), f"{time.time() - t0:.0f}s")


if __name__ == "__main__":
    main()
