"""Parse match LPGF records into per-ply JSON (LPPN before move, mover, Kijin-or-not, move tuple).

Usage: py -3.12 -I tools/loss_parse.py <games_dir> <out.json>
"""
import json, pathlib, sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "ref" / "gui"))
from engine.records import load_record      # noqa: E402
from engine.lppn import to_lppn             # noqa: E402
from engine.pieces import Player            # noqa: E402
from engine import rules                    # noqa: E402


def sq(v):
    return "-" if v is None else f"{v[0]},{v[1]}"


def tup(m):
    fac = "-" if m.facing is None else str(m.facing)
    return f"{m.kind} {sq(m.src)} {sq(m.dst)} {m.ptype.name} {fac} {m.rotate_after}"


def parse(path):
    text = path.read_text(encoding="utf8")
    game, meta = load_record(text, path.name)
    hdr = {l.split(":", 1)[0].strip(): l.split(":", 1)[1].strip() for l in text.splitlines()[:8] if ":" in l}
    kijin_cam = "Kijin" in hdr.get("Kỳ Thủ Cầm Cam", "")
    winner = hdr.get("Kỳ Thủ Thắng", "")
    kijin_won = "Kijin" in winner
    path_nodes = []
    n = game.root
    while n.children:
        n = n.children[0]
        path_nodes.append(n)
    board, cur = game.get_base_position()
    start = to_lppn(board, cur)
    plies = []
    for i, node in enumerate(path_nodes):
        lp = to_lppn(board, cur, ply=i)
        kij = (cur == Player.CAM) == kijin_cam
        plies.append({"ply": i + 1, "lppn": lp, "mover": cur.name, "kijin": kij,
                      "move": tup(node.move), "san": node.notation_text})
        rules.apply_move(board, cur, node.move)
        cur = rules.other(cur)
    final = to_lppn(board, cur, ply=len(path_nodes))
    return {"file": path.name, "kijin_cam": kijin_cam, "kijin_won": kijin_won, "start": start,
            "plies": plies, "final": final, "n": len(path_nodes)}


def main():
    d, out = pathlib.Path(sys.argv[1]), sys.argv[2]
    res = [parse(p) for p in sorted(d.glob("game_*.lpgf"))]
    pathlib.Path(out).write_text(json.dumps(res, ensure_ascii=False), encoding="utf8")
    print(len(res), "games;", sum(not g["kijin_won"] for g in res), "Kijin losses")


if __name__ == "__main__":
    main()
