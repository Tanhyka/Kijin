"""Build opening files for Kijin matches.

hvh: positions from the 238 human games (CLP_dataset/LPGF/HvH, read-only) after N plies
     (default: ply 8..16, one per game, chosen with a fixed seed), skipping finished games.
Output lines are LPPN; 'startpos' lines are added with --startpos K.

Usage: py -3.12 -I tools/make_openings.py --out data/openings/ladder.txt --startpos 40 --seed 1
"""
import argparse, pathlib, random, sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "ref" / "gui"))
from engine import rules                    # noqa: E402
from engine.lppn import to_lppn             # noqa: E402
from engine.records import load_record      # noqa: E402

HVH_DIR = pathlib.Path(r"E:\all-code\Code1\CLP_dataset\LPGF\HvH")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    ap.add_argument("--startpos", type=int, default=40)
    ap.add_argument("--min-ply", type=int, default=8)
    ap.add_argument("--max-ply", type=int, default=16)
    ap.add_argument("--seed", type=int, default=1)
    a = ap.parse_args()
    rng = random.Random(a.seed)
    lines = ["startpos"] * a.startpos
    for f in sorted(HVH_DIR.glob("*.lpgf")):
        game, _ = load_record(f.read_text(encoding="utf8"), f.name)
        node, moves = game.root, []
        while node.children:
            node = node.children[0]
            moves.append(node.move)
        target = rng.randint(a.min_ply, a.max_ply)
        if len(moves) <= target + 10:
            continue
        board, side = game.base_board.clone(), game.base_current
        for mv in moves[:target]:
            rules.apply_move(board, side, mv)
            side = rules.other(side)
        if rules.game_status(board, side) != "ongoing":
            continue
        lines.append(to_lppn(board, side, ply=0))
    out = pathlib.Path(a.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text("# Kijin openings: startpos + HvH (ply %d-%d), seed %d\n" % (a.min_ply, a.max_ply, a.seed)
                   + "\n".join(lines) + "\n", encoding="utf8")
    print(f"{len(lines)} openings ({a.startpos} startpos) -> {out}")


if __name__ == "__main__":
    main()
