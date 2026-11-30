"""Homei ladder: play Kijin against successive Homei versions until one is not beaten.

A rung is passed when score > 0.55 and LOS >= 0.95 (max --games games, early stop by LOS),
or score >= 0.80 after 60 games. Not passed -> the ladder stops there (analyse losses, improve).

Usage: py -3.12 -I tools/ladder.py --kijin release/Kijin_v1-0.exe [--start v1] [--minutes 115] [--light]
       (match settings: --tc 150 --threads 1 --hash 64 --concurrency 5 by default)
"""
import argparse, json, pathlib, subprocess, sys, time

ROOT = pathlib.Path(__file__).resolve().parents[1]
RUNGS = ["v1", "v2", "v3", "v3-2", "v3-3", "v4", "v4-1", "v4-2", "v4-3", "v4-4", "v4-5", "v4-6_nnue", "v4-9"]
NNUE_RUNGS = {"v4-6_nnue", "v4-9"}  # v4-9: only net shipped in Homei's release folder is homei_v46_gen1.nn


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--kijin", required=True)
    ap.add_argument("--start", default="v1")
    ap.add_argument("--tc", default="150")
    ap.add_argument("--threads", type=int, default=1)
    ap.add_argument("--hash", type=int, default=64)
    ap.add_argument("--concurrency", type=int, default=5)
    ap.add_argument("--games", type=int, default=200)
    ap.add_argument("--minutes", type=float, default=0)
    ap.add_argument("--openings", default=str(ROOT / "data" / "openings" / "ladder.txt"))
    ap.add_argument("--light", action="store_true")
    a = ap.parse_args()
    t_end = time.time() + a.minutes * 60 if a.minutes else None
    tag = pathlib.Path(a.kijin).stem
    log = []
    for rung in RUNGS[RUNGS.index(a.start):]:
        left = (t_end - time.time()) / 60 if t_end else 0
        if t_end and left < 3:
            print("time budget exhausted"); break
        name = f"ladder_{tag}_vs_{rung}_{a.tc}_{time.strftime('%Y%m%d_%H%M')}"
        cmd = [sys.executable, "-I", str(ROOT / "tools" / "match.py"), "--a", a.kijin,
               "--b", str(ROOT / "opponents" / f"Homei_{rung}.exe"), "--tc", a.tc, "--games", str(a.games),
               "--threads", str(a.threads), "--hash", str(a.hash), "--concurrency", str(a.concurrency),
               "--openings", a.openings, "--stop-los", "0.03", "--fast-pass", "0.8", "--name", name]
        if rung in NNUE_RUNGS:
            cmd += ["--b-nnue", str(ROOT / "opponents" / "homei_v46_gen1.nn")]
        if t_end:
            cmd += ["--minutes", f"{left:.1f}"]
        if a.light:
            cmd.append("--light")
        print(f"=== rung {rung} ===", flush=True)
        subprocess.run(cmd)
        sp = ROOT / "games" / name / "summary.json"
        s = json.loads(sp.read_text(encoding="utf8")) if sp.exists() else {"games": 0}
        n = s.get("games", 0)
        passed = n > 0 and ((s["score"] > 0.55 and s["los"] >= 0.95) or (n >= 60 and s["score"] >= 0.8))
        entry = {"rung": rung, "games": n, "w": s.get("wins"), "l": s.get("losses"), "d": s.get("draws"),
                 "score": s.get("score"), "elo": s.get("elo"), "los": s.get("los"), "passed": passed,
                 "timeouts": s.get("timeouts"), "name": name}
        log.append(entry)
        print("RESULT", json.dumps(entry), flush=True)
        if not passed:
            break
    out = ROOT / "reports" / f"ladder_{tag}_{time.strftime('%Y%m%d_%H%M')}.json"
    out.write_text(json.dumps(log, indent=1), encoding="utf8")
    print("ladder log ->", out)


if __name__ == "__main__":
    main()
