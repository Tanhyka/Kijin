"""Shared constants and helpers for Kijin NNUE v1 (contract: reports/nnue_v1_spec.md).

Do NOT change any constant here without changing the C++ side and the spec.
"""
from __future__ import annotations

import numpy as np

# ---- Feature set (spec section 2) -------------------------------------------
N_FEATURES = 6736
OFF_BELOW = 5184   # pieces under the top of a stack
OFF_HAND = 6480    # pieces in hand (cumulative k = 1..min(n,18))
OFF_RES = 6732     # reserve LONG / PHUONG
HAND_MAX = 18

# ---- Architecture (spec section 3) ------------------------------------------
FT_OUT = 256
L1_OUT = 32
L2_OUT = 32
EVAL_SCALE = 600          # float output * 600 = cp (side to move)

# ---- Quantization (spec section 4) ------------------------------------------
FT_Q = 127                # FT weight/bias scale, activation clamp 0..127
W_Q = 64                  # L1/L2/OUT weight scale, >> 6
OUT_DEN = FT_Q * W_Q      # 8128: raw units per 1.0 at the output
W_CLIP = 127.0 / W_Q      # float clip for L1/L2/OUT weights
MAX_ACTIVE = 40           # every position has exactly 40 features per perspective (C++ dump)
# Float clip for FT weights and bias: bias + 40 active rows can never leave int16
# (41 * round(6.29 * 127) = 32759 < 32767), so the wrapping int16 accumulator never wraps.
FT_CLIP = 32767.0 / FT_Q / (MAX_ACTIVE + 1)

NN_MAGIC = b"KJNNUE1\n"     # plain net: eval = nnue_cp
NN2_MAGIC = b"KJNNUE2\n"    # residual net (spec 8b): eval = clamp(HCE + nnue_cp, +-28999)
RESIDUAL_CLAMP = 28999
FEAT_MAGIC = b"KJFEAT1\n"
FEAT2_MAGIC = b"KJFEAT2\n"  # adds i16 hce after score


def board_top_index(rc: int, t: int, rf: int, rs: int) -> int:
    return ((rc * 8 + t) * 4 + rf) * 81 + rs


def board_below_index(rc: int, t: int, rs: int) -> int:
    return OFF_BELOW + (rc * 8 + t) * 81 + rs


def hand_index(rc: int, t: int, k: int) -> int:
    """t = 1..7, k = 1..18"""
    return OFF_HAND + (rc * 7 + (t - 1)) * HAND_MAX + (k - 1)


def res_index(rc: int, i: int) -> int:
    return OFF_RES + rc * 2 + i


def build_perspective_map() -> np.ndarray:
    """M[f] = index of the same piece seen from the other perspective.

    Derived from spec section 1: switching perspective flips rc, rotates the
    square (rs -> 80 - rs) and flips the facing (rf -> (rf + 2) & 3). Hand and
    reserve features only flip rc. Hence them = M[us] as a multiset for every
    position; the loader verifies this against the C++ dump.
    """
    m = np.empty(N_FEATURES, dtype=np.int64)
    for rc in range(2):
        for t in range(8):
            for rf in range(4):
                for rs in range(81):
                    m[board_top_index(rc, t, rf, rs)] = board_top_index(1 - rc, t, (rf + 2) & 3, 80 - rs)
            for rs in range(81):
                m[board_below_index(rc, t, rs)] = board_below_index(1 - rc, t, 80 - rs)
        for t in range(1, 8):
            for k in range(1, HAND_MAX + 1):
                m[hand_index(rc, t, k)] = hand_index(1 - rc, t, k)
        for i in range(2):
            m[res_index(rc, i)] = res_index(1 - rc, i)
    assert np.array_equal(np.sort(m), np.arange(N_FEATURES)), "perspective map is not a permutation"
    assert np.array_equal(m[m], np.arange(N_FEATURES)), "perspective map is not an involution"
    return m


PERSPECTIVE_MAP = build_perspective_map()


def feature_hash_table(seed: int = 0x4B494A49) -> np.ndarray:
    """Random 64-bit value per feature; a record hash is the wrapped sum over
    its features (order independent, multiset aware)."""
    rng = np.random.Generator(np.random.PCG64(seed))
    return rng.integers(0, 2**63 - 1, size=N_FEATURES, dtype=np.int64).astype(np.uint64) * np.uint64(2) + np.uint64(1)


HASH_TABLE = feature_hash_table()
