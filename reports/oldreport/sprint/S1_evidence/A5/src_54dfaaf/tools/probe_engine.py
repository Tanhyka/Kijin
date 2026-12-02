"""Black-box probe of a clp-ep 1 engine: handshake, movetime and byoyomi clock behaviour.

Usage: py -3.12 -I tools/probe_engine.py <engine.exe> [--threads 4] [--hash 256]
"""
import argparse, subprocess, sys, time, pathlib

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "ref" / "gui"))
from engine.game import Game            # noqa: E402  (GUI rules copy, read-only reference)
from engine.protocol import export_game  # noqa: E402
import base64, json  # noqa: E402


def encode(v):
    # same wire encoding as the GUI client (base64url JSON, no padding)
    return base64.urlsafe_b64encode(json.dumps(v, ensure_ascii=False, separators=(",", ":")).encode("utf8")).decode().rstrip("=")


class Eng:
    def __init__(self, path):
        path = str(pathlib.Path(path).resolve())
        self.p = subprocess.Popen([path], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                  stderr=subprocess.DEVNULL, text=True, bufsize=1,
                                  cwd=str(pathlib.Path(path).parent))

    def send(self, s):
        self.p.stdin.write(s + "\n"); self.p.stdin.flush()

    def until(self, pred):
        lines = []
        while True:
            line = self.p.stdout.readline()
            if not line:
                raise RuntimeError("engine closed: " + "|".join(lines[-5:]))
            line = line.strip(); lines.append(line)
            if pred(line):
                return lines


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("engine"); ap.add_argument("--threads", type=int, default=4)
    ap.add_argument("--hash", type=int, default=256)
    ap.add_argument("--nobook", action="store_true")
    a = ap.parse_args()
    e = Eng(a.engine)
    e.send("clp 1"); hs = e.until(lambda l: l == "clpok")
    print("\n".join(l for l in hs if l.startswith(("id ", "capability"))))
    e.send(f"setoption name Threads value {a.threads}")
    e.send(f"setoption name Hash value {a.hash}")
    if a.nobook:
        e.send("setoption name OwnBook value 0")
    e.send("isready"); e.until(lambda l: l == "readyok")
    state = encode(export_game(Game()))
    tests = [
        ("movetime 150", "movetime 150"),
        ("movetime 1000", "movetime 1000"),
        ("clock 6s+0.4s byo", "camtime 6000 xanhtime 6000 caminc 0 xanhinc 0 camperiod 400 xanhperiod 400"),
        ("byoyomi only 0.4s", "camtime 0 xanhtime 0 caminc 0 xanhinc 0 camperiod 400 xanhperiod 400"),
    ]
    for rid, (name, go) in enumerate(tests, 1):
        e.send("position state64 " + state); e.until(lambda l: l.startswith("positionok") or l.startswith("error"))
        t0 = time.perf_counter(); e.send(f"go id {rid} {go}")
        out = e.until(lambda l: l.startswith("bestmove") or l.startswith("error"))
        dt = (time.perf_counter() - t0) * 1000
        print(f"{name:20s} -> {dt:7.1f} ms | {out[-1][:90]}")
    e.send("quit")


if __name__ == "__main__":
    main()
