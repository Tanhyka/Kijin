"""Parallel self-play data generation with Kijin's `gensfen` command.

Runs --procs single-threaded Kijin processes, each producing chunks of --chunk games into
data/selfplay/<tag>/part_<proc>_<chunk>.txt ("lppn|score|result" lines). Between chunks it
checks the compute window (tools/window.py) and the --minutes budget, so it can be stopped
and resumed (chunk files already written are kept; seeds never repeat).

Usage: py -3.12 -I tools/gensfen.py --kijin release/Kijin_v1-2.exe --tag gen0 --procs 10 \
          --nodes 20000 --chunk 20 [--minutes 50] [--light]
"""
import argparse, pathlib, subprocess, sys, time, zlib

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import window  # noqa: E402

LIMIT_BYTES = 32 * 1024 ** 3  # leave room under the 40 GB Kijin budget


def kijin_bytes():
    return sum(f.stat().st_size for f in ROOT.rglob("*") if f.is_file() and "external" not in f.parts)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--kijin", required=True)
    ap.add_argument("--tag", required=True)
    ap.add_argument("--procs", type=int, default=10)
    ap.add_argument("--nodes", type=int, default=20000)
    ap.add_argument("--chunk", type=int, default=20)
    ap.add_argument("--random-plies", type=int, default=8)
    ap.add_argument("--minutes", type=float, default=0)
    ap.add_argument("--light", action="store_true")
    ap.add_argument("--extra", default="", help="extra gensfen key=value options, e.g. 'open_limit=300 adj=2500'")
    a = ap.parse_args()
    if a.procs > window.MAX_THREADS:
        sys.exit("too many processes")
    out = ROOT / "data" / "selfplay" / a.tag
    out.mkdir(parents=True, exist_ok=True)
    deadline = time.time() + a.minutes * 60 if a.minutes else None
    exe = str(pathlib.Path(a.kijin).resolve())
    next_chunk = len(list(out.glob("part_*.txt")))  # resume: new seeds after existing chunks

    def may_start():
        if deadline and time.time() > deadline:
            return False
        if kijin_bytes() > LIMIT_BYTES:
            print("disk budget reached"); return False
        return a.light or window.can_start()

    running = {}
    while True:
        while len(running) < a.procs and may_start():
            c = next_chunk; next_chunk += 1
            f = out / f"part_{c:05d}.txt"
            seed = 1_000_003 * (zlib.crc32(a.tag.encode()) % 1000 + 1) + c
            p = subprocess.Popen([exe], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
            p.stdin.write(f"gensfen {a.chunk} {a.nodes} {seed} {f} {a.random_plies} {a.extra}\nquit\n"); p.stdin.flush()
            running[p] = (c, time.time())
        if not running:
            break
        time.sleep(2)
        for p in list(running):
            if p.poll() is not None:
                c, t0 = running.pop(p)
                print(f"chunk {c} done in {time.time() - t0:.0f}s: {p.stdout.read().strip()}", flush=True)
            elif not a.light and window.must_stop():
                p.kill(); running.pop(p)  # partial chunk file is still valid line by line
    total = sum(1 for f in out.glob("part_*.txt") for _ in open(f, encoding="utf8"))
    print(f"{a.tag}: {total} positions in {out}")


if __name__ == "__main__":
    main()
