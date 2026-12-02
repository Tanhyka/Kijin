"""Per-move CLP features of match games (no engine): move kind, captures (stacks), checks, drops near
the enemy king, king-zone pressure, material (Kijin HCE weights). Used by the loss analysis.

Usage: py -3.12 -I tools/loss_patterns.py <games_dir> <out.json>
"""
import json, pathlib, sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "ref" / "gui"))
from engine.records import load_record      # noqa: E402
from engine.pieces import Player, PieceType  # noqa: E402
from engine import rules                    # noqa: E402

TOP = {"TUONG": 401, "SI": 314, "KI": 230, "XA": 184, "LONG": 524, "PHUONG": 410, "BINH": 111, "VUONG": 0}
HAND = {"TUONG": 373, "SI": 234, "KI": 380, "XA": 250, "LONG": 463, "PHUONG": 385, "BINH": 82, "VUONG": 0}
RES = {"LONG": 950, "PHUONG": 850}


def material(board, pl):
    v = 0
    for r in range(9):
        for c in range(9):
            for p in board.grid[r][c].stack:
                v += (TOP[p.ptype.name]) * (1 if p.owner is pl else -1)
    for side, s in ((pl, 1), (rules.other(pl), -1)):
        v += s * sum(HAND[t.name] for t in board.prisoners[side])
        v += s * sum(RES[t.name] for t in board.reserve[side])
    return v


def zone(board, pl):
    k = board.find_king(pl)
    if not k:
        return 0, 0, 0
    att = esc = own = 0
    for dr in (-1, 0, 1):
        for dc in (-1, 0, 1):
            r, c = k[0] + dr, k[1] + dc
            if not (0 <= r < 9 and 0 <= c < 9):
                continue
            a = rules.is_attacked(board, r, c, rules.other(pl))
            att += a
            sq = board.grid[r][c]
            if (dr or dc):
                if sq.stack and sq.owner is pl:
                    own += 1
                elif not a:
                    esc += 1
    return att, esc, own


def analyse(path):
    text = path.read_text(encoding="utf8")
    game, _ = load_record(text, path.name)
    hdr = {l.split(":", 1)[0].strip(): l.split(":", 1)[1].strip() for l in text.splitlines()[:8] if ":" in l}
    kijin_cam = "Kijin" in hdr.get("Kỳ Thủ Cầm Cam", "")
    kijin_won = "Kijin" in hdr.get("Kỳ Thủ Thắng", "")
    kp = Player.CAM if kijin_cam else Player.XANH
    nodes, n = [], game.root
    while n.children:
        n = n.children[0]
        nodes.append(n)
    board, cur = game.get_base_position()
    out = []
    for i, node in enumerate(nodes):
        m = node.move
        enemy = rules.other(cur)
        ek = board.find_king(enemy)
        src_res = m.kind == "drop" and m.ptype in board.reserve[cur]
        pris_before = len(board.prisoners[cur])
        cap_val = 0
        if m.kind in ("single", "team"):
            d = board.grid[m.dst[0]][m.dst[1]]
            if d.stack and d.owner is enemy:
                cap_val = sum(TOP[p.ptype.name] + HAND[p.ptype.name] for p in d.stack)
        rules.apply_move(board, cur, m)
        ncap = len(board.prisoners[cur]) - pris_before
        dist = None
        if m.dst and ek:
            dist = max(abs(m.dst[0] - ek[0]), abs(m.dst[1] - ek[1]))
        h = len(board.grid[m.dst[0]][m.dst[1]].stack) if m.dst else len(board.grid[m.src[0]][m.src[1]].stack)
        katt, kesc, kown = zone(board, kp)
        hatt, hesc, hown = zone(board, rules.other(kp))
        out.append({"ply": i + 1, "kijin": cur is kp, "kind": m.kind, "res": src_res, "rot": m.rotate_after,
                    "ncap": ncap, "capv": cap_val, "check": rules.is_in_check(board, enemy), "dist": dist, "h": h,
                    "ptype": m.ptype.name if m.ptype else None, "mat": material(board, kp),
                    "katt": katt, "kesc": kesc, "kown": kown, "hatt": hatt, "hesc": hesc, "hown": hown,
                    "san": node.notation_text})
        cur = enemy
    return {"file": path.name, "kijin_cam": kijin_cam, "kijin_won": kijin_won, "moves": out}


def main():
    d, o = pathlib.Path(sys.argv[1]), sys.argv[2]
    res = [analyse(p) for p in sorted(d.glob("game_*.lpgf"))]
    pathlib.Path(o).write_text(json.dumps(res, ensure_ascii=False), encoding="utf8")
    print(len(res))


if __name__ == "__main__":
    main()
