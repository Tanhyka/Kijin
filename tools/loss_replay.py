"""Replay one game position through the real protocol (clp-ep 1, with game history) and print Kijin's move.

Usage: py -3.12 -I tools/loss_replay.py <game.lpgf> <ply> [movetime_ms] [threads] [repeats]
<ply> = the ply number Kijin is about to play (position before that move).
"""
import pathlib, sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "ref" / "gui"))
sys.path.insert(0, str(ROOT / "tools"))
from engine.records import load_record      # noqa: E402
from engine.protocol import export_game     # noqa: E402
from match import EngineProc                # noqa: E402


def main():
    path, ply = pathlib.Path(sys.argv[1]), int(sys.argv[2])
    ms = int(sys.argv[3]) if len(sys.argv) > 3 else 150
    th = int(sys.argv[4]) if len(sys.argv) > 4 else 1
    rep = int(sys.argv[5]) if len(sys.argv) > 5 else 3
    game, _ = load_record(path.read_text(encoding="utf8"), path.name)
    n, nodes = game.root, []
    while n.children:
        n = n.children[0]
        nodes.append(n)
    game.go_to_node(nodes[ply - 2] if ply >= 2 else game.root)
    print("played in game:", nodes[ply - 1].notation_text, nodes[ply - 1].move)
    e = EngineProc(ROOT / "release" / "Kijin_v1-8.exe", {"Threads": th, "Hash": 64})
    for _ in range(rep):
        mv, t, info = e.go(export_game(game), f"movetime {ms}", 10)
        print(f"{t:.0f}ms", mv, (info or {}).get("score"), (info or {}).get("depth"))
    e.close()


if __name__ == "__main__":
    main()
