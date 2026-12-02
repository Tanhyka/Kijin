"""Synthetic KJFEAT1 generator, ONLY for testing the trainer / exporter / qsim
pipeline before the real C++ dump exists. Never train a real net on this.

Positions are random piece sets in the side-to-move perspective; `them` is
PERSPECTIVE_MAP[us] in shuffled order (as the C++ dump may order it
differently). Score = hidden material + piece-square terms, result sampled
from a sigmoid of the score.

    py -3.12 tools/nnue/synth.py out.kjfeat --n 200000 --seed 1
"""
from __future__ import annotations

import argparse
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import (FEAT2_MAGIC, FEAT_MAGIC, HAND_MAX, PERSPECTIVE_MAP, board_below_index,  # noqa: E402
                    board_top_index, hand_index, res_index)


def gen(n: int, seed: int):
    rng = np.random.default_rng(seed)
    mat = np.array([0, 100, 250, 300, 450, 500, 700, 900], dtype=np.float64)
    pst = rng.normal(0, 20, size=(8, 4, 81))
    hand_v = np.array([0, 90, 230, 280, 420, 480, 650, 850], dtype=np.float64)
    for _ in range(n):
        us = []
        val = 0.0
        hce_val = 0.0
        squares = rng.permutation(81)
        si = 0
        for rc in (0, 1):
            sgn = 1.0 if rc == 0 else -1.0
            # king
            s = int(squares[si]); si += 1
            f = int(rng.integers(4))
            us.append(board_top_index(rc, 0, f, s))
            npieces = int(rng.integers(4, 16))
            for _ in range(npieces):
                s = int(squares[si]); si += 1
                t = int(rng.integers(1, 8)); f = int(rng.integers(4))
                us.append(board_top_index(rc, t, f, s))
                ps = s if rc == 0 else 80 - s
                val += sgn * (mat[t] + pst[t, f, ps])
                hce_val += sgn * mat[t]
                for _ in range(int(rng.integers(0, 3)) if rng.random() < 0.2 else 0):
                    tb = int(rng.integers(1, 8))
                    us.append(board_below_index(rc, tb, s))
                    val += sgn * 0.5 * mat[tb]
                    hce_val += sgn * 0.5 * mat[tb]
            for t in range(1, 8):
                if rng.random() < 0.25:
                    cnt = int(rng.integers(1, 4 if t > 1 else HAND_MAX + 3))
                    for k in range(1, min(cnt, HAND_MAX) + 1):
                        us.append(hand_index(rc, t, k))
                    val += sgn * hand_v[t] * cnt
                    hce_val += sgn * hand_v[t] * cnt
            for i in range(2):
                if rng.random() < 0.3:
                    us.append(res_index(rc, i))
                    val += sgn * 150
                    hce_val += sgn * 150
        val += 30.0  # tempo
        score = int(np.clip(round(val + rng.normal(0, 40)), -10000, 10000))
        p = 1.0 / (1.0 + np.exp(-val / 350.0))
        r = rng.random()
        result = 0 if r < 0.08 else (1 if rng.random() < p else -1)
        us = rng.permutation(np.asarray(us, dtype=np.int64))
        them = rng.permutation(PERSPECTIVE_MAP[us])
        # "HCE": knows material only (no piece-square terms) -> residual has something to learn
        hce = int(np.clip(round(hce_val + 30.0), -10000, 10000))
        yield score, result, us, them, hce


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out")
    ap.add_argument("--n", type=int, default=100000)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--v2", action="store_true", help="write KJFEAT2 (with hce field)")
    a = ap.parse_args()
    with open(a.out, "wb") as f:
        f.write(FEAT2_MAGIC if a.v2 else FEAT_MAGIC)
        for score, result, us, them, hce in gen(a.n, a.seed):
            f.write(np.array([score], "<i2").tobytes())
            if a.v2:
                f.write(np.array([hce], "<i2").tobytes())
            f.write(np.array([result], "i1").tobytes())
            f.write(bytes([len(us)]))
            f.write(us.astype("<u2").tobytes())
            f.write(them.astype("<u2").tobytes())
    print(f"wrote {a.n} synthetic records to {a.out}")


if __name__ == "__main__":
    main()
