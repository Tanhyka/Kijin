"""For given LPPN positions (opponent to move after a Kijin move), ask Kijin (protocol, Threads 1) to search
for the side to move with DfpnPct on/off and report whether a forced mate is found.

Usage: py -3.12 -I tools/loss_threatcheck.py <list.json> <movetime_ms>   (list of {"lppn":..., "tag":...})
"""
import json, pathlib, sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "ref" / "gui"))
sys.path.insert(0, str(ROOT / "tools"))
from engine.game import Game                # noqa: E402
from engine.lppn import from_lppn           # noqa: E402
from engine.protocol import export_game     # noqa: E402
from match import EngineProc                # noqa: E402


def main():
    items = json.loads(pathlib.Path(sys.argv[1]).read_text(encoding="utf8"))
    ms = int(sys.argv[2])
    for pct in (0, 100):
        e = EngineProc(ROOT / "release" / "Kijin_v1-8.exe", {"Threads": 1, "Hash": 64, "DfpnPct": pct})
        for it in items:
            g = Game()
            p = from_lppn(it["lppn"])
            g.set_base_position(p.board, p.turn)
            mv, t, info = e.go(export_game(g), f"movetime {ms}", 10)
            sc = (info or {}).get("score") or {}
            print(f"DfpnPct={pct:3d} {it['tag']:22s} {t:5.0f}ms {sc.get('kind')} {sc.get('value')} depth {(info or {}).get('depth')}")
        e.close()


if __name__ == "__main__":
    main()
