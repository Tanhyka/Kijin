"""Texel-style tuning of material values from Kijin's own game records (games/*/).

Features per position (CAM minus XANH): pieces on board by type (top and buried separately)
and pieces in hand by type. Label: game result from CAM's view (1 / 0.5 / 0). Fits a logistic
model P(CAM wins) = sigmoid(w . x / 400) and prints values in centipawn-like units
(scaled so that BINH on board = 100).

Allowed data only: Kijin vs Kijin and Kijin vs Homei games (results), never Homei evaluations.
Usage: py -3.12 -I tools/texel_material.py [--min-ply 10]
"""
import argparse, json, pathlib, sys

import numpy as np

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "ref" / "gui"))
from engine import rules                    # noqa: E402
from engine.records import load_record      # noqa: E402
from engine.pieces import Player, PieceType  # noqa: E402

TYPES = [t for t in PieceType if t is not PieceType.VUONG]
NAMES = [t.name for t in TYPES]


def features(board):
    x = np.zeros(3 * len(TYPES))
    for r in range(9):
        for c in range(9):
            st = board.sq(r, c).stack
            for i, p in enumerate(st):
                if p.ptype is PieceType.VUONG:
                    continue
                sgn = 1 if p.owner is Player.CAM else -1
                j = TYPES.index(p.ptype) + (0 if i == len(st) - 1 else len(TYPES))
                x[j] += sgn
    for pl, sgn in ((Player.CAM, 1), (Player.XANH, -1)):
        for t in board.prisoners[pl]:
            x[2 * len(TYPES) + TYPES.index(t)] += sgn
        for t in board.reserve[pl]:
            x[2 * len(TYPES) + TYPES.index(t)] += sgn
    return x


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--min-ply", type=int, default=10)
    a = ap.parse_args()
    X, Y = [], []
    games = 0
    for summ in sorted((ROOT / "games").glob("*/summary.json")):
        s = json.loads(summ.read_text(encoding="utf8"))
        for i, g in enumerate(s.get("games_detail", [])):
            f = summ.parent / f"game_{i:04d}.lpgf"
            if not f.exists() or g["result"] not in ("A", "B", "D"):
                continue
            if "timeout" in (g["reason"] or "") or "illegal" in (g["reason"] or "") or "crash" in (g["reason"] or ""):
                continue  # only games decided on the board
            a_cam = g["a_is_cam"]
            y = 0.5 if g["result"] == "D" else (1.0 if (g["result"] == "A") == a_cam else 0.0)
            try:
                game, _ = load_record(f.read_text(encoding="utf8"), f.name)
            except Exception:
                continue
            node, board, side, ply = game.root, game.base_board.clone(), game.base_current, 0
            while node.children:
                node = node.children[0]
                rules.apply_move(board, side, node.move)
                side = rules.other(side)
                ply += 1
                if ply >= a.min_ply:
                    X.append(features(board)); Y.append(y)
            games += 1
    X, Y = np.array(X), np.array(Y)
    print(f"games={games} positions={len(Y)}")
    w = np.zeros(X.shape[1])
    lr = 0.5
    for it in range(4000):
        p = 1 / (1 + np.exp(-X @ w / 4))
        grad = X.T @ (p - Y) / len(Y) + 1e-4 * w
        w -= lr * grad
    p = 1 / (1 + np.exp(-X @ w / 4))
    loss = -np.mean(Y * np.log(p + 1e-9) + (1 - Y) * np.log(1 - p + 1e-9))
    scale = 100 / w[NAMES.index("BINH")] if w[NAMES.index("BINH")] > 0 else 100
    print(f"logloss={loss:.4f}")
    for k, label in enumerate(("board(top)", "board(buried)", "hand")):
        vals = {n: round(w[k * len(TYPES) + j] * scale) for j, n in enumerate(NAMES)}
        print(label, vals)


if __name__ == "__main__":
    main()
