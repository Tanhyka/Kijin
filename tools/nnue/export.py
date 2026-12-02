"""Export a trained checkpoint to the Kijin `.nn` format (spec sections 4 and 5).

    py -3.12 tools/nnue/export.py networks/kijin_nn_g01_best.pt networks/kijin_nn_g01.nn
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import sys

import numpy as np
import torch

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import FT_OUT, FT_Q, L1_OUT, L2_OUT, N_FEATURES, NN2_MAGIC, NN_MAGIC, OUT_DEN, W_Q  # noqa: E402


def _q(x: torch.Tensor, scale: float, dtype, name: str, warn: list):
    v = np.round(x.detach().cpu().double().numpy() * scale)
    info = np.iinfo(dtype)
    n_out = int(((v < info.min) | (v > info.max)).sum())
    if n_out:
        warn.append(f"{name}: {n_out} values outside {dtype.__name__} range, saturated")
    return np.clip(v, info.min, info.max).astype(dtype)


def quantize(sd: dict):
    warn: list[str] = []
    q = dict(
        ft_bias=_q(sd["ft_b"], FT_Q, np.int16, "ft_bias", warn),
        ft_weight=_q(sd["ft_w"], FT_Q, np.int16, "ft_weight", warn),
        l1_bias=_q(sd["l1.bias"], OUT_DEN, np.int32, "l1_bias", warn),
        l1_weight=_q(sd["l1.weight"], W_Q, np.int8, "l1_weight", warn),
        l2_bias=_q(sd["l2.bias"], OUT_DEN, np.int32, "l2_bias", warn),
        l2_weight=_q(sd["l2.weight"], W_Q, np.int8, "l2_weight", warn),
        out_bias=_q(sd["out.bias"], OUT_DEN, np.int32, "out_bias", warn),
        out_weight=_q(sd["out.weight"], W_Q, np.int8, "out_weight", warn),
    )
    assert q["ft_weight"].shape == (N_FEATURES, FT_OUT)
    assert q["l1_weight"].shape == (L1_OUT, 2 * FT_OUT)
    assert q["l2_weight"].shape == (L2_OUT, L1_OUT)
    assert q["out_weight"].shape == (1, L2_OUT)
    return q, warn


def serialize(q: dict, magic: bytes = NN_MAGIC) -> bytes:
    parts = [magic, np.array([N_FEATURES, FT_OUT, L1_OUT, L2_OUT], "<u4").tobytes()]
    for key, dt in (("ft_bias", "<i2"), ("ft_weight", "<i2"),
                    ("l1_bias", "<i4"), ("l1_weight", "i1"),
                    ("l2_bias", "<i4"), ("l2_weight", "i1"),
                    ("out_bias", "<i4"), ("out_weight", "i1")):
        parts.append(np.ascontiguousarray(q[key]).astype(dt).tobytes())
    body = b"".join(parts)
    checksum = int(np.frombuffer(body, dtype=np.uint8).sum(dtype=np.uint64)) & 0xFFFFFFFF
    return body + np.array([checksum], "<u4").tobytes()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("checkpoint")
    ap.add_argument("out")
    ap.add_argument("--data", default=None, help="KJFEAT1 file: report max |accumulator| on a sample")
    ap.add_argument("--n", type=int, default=50000, help="records to sample from --data")
    a = ap.parse_args()
    ck = torch.load(a.checkpoint, map_location="cpu", weights_only=False)
    q, warn = quantize(ck["model"])
    residual = bool(ck.get("residual", False))
    blob = serialize(q, NN2_MAGIC if residual else NN_MAGIC)
    os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
    with open(a.out, "wb") as f:
        f.write(blob)
    for w in warn:
        print("WARNING:", w)
    sha = hashlib.sha256(blob).hexdigest()
    side = dict(source=os.path.abspath(a.checkpoint), epoch=ck.get("epoch"), best_val=ck.get("best_val"),
                K=ck.get("K"), residual=residual, magic=("KJNNUE2" if residual else "KJNNUE1"), bytes=len(blob), sha256=sha, warnings=warn,
                ft_weight_absmax=int(np.abs(q["ft_weight"].astype(np.int32)).max()),
                l1_weight_absmax=int(np.abs(q["l1_weight"].astype(np.int32)).max()))
    # Worst case bound: bias + 40 largest rows per neuron (guaranteed no int16 wrap if < 32768)
    from common import MAX_ACTIVE
    fw = np.abs(q["ft_weight"].astype(np.int64))
    bound = int((np.abs(q["ft_bias"].astype(np.int64)) + np.sort(fw, axis=0)[-MAX_ACTIVE:].sum(0)).max())
    side["acc_worst_case_bound"] = bound
    print(f"accumulator worst-case bound {bound} (int16 limit 32767)")
    if a.data:
        from kjfeat import read_raw
        _, _, n, payload, start, _ = read_raw(a.data, a.n)
        ftw = q["ft_weight"].astype(np.int64)
        mx = 0
        for c0 in range(0, len(n), 2048):
            nn_ = n[c0:c0 + 2048].astype(np.int64)
            st = start[c0:c0 + 2048]
            for side_i in (0, 1):
                L = int(nn_.sum())
                rec_of = np.repeat(np.arange(len(nn_)), nn_)
                within = np.arange(L) - np.repeat(np.cumsum(nn_) - nn_, nn_)
                feats = payload[(st + side_i * nn_)[rec_of] + within].astype(np.int64)
                acc = np.add.reduceat(ftw[feats], np.cumsum(nn_) - nn_, axis=0) + q["ft_bias"]
                mx = max(mx, int(np.abs(acc).max()))
        side["acc_max_abs_sample"] = mx
        side["acc_sample_records"] = int(len(n))
        print(f"max |accumulator| on {len(n)} records of {a.data}: {mx}")
    with open(a.out + ".json", "w", encoding="utf-8") as f:
        json.dump(side, f, indent=2)
    print(f"wrote {a.out} [{side['magic']}] ({len(blob)} bytes, sha256 {sha[:16]}...)")


if __name__ == "__main__":
    main()
