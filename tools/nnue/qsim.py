"""Pure-integer simulation of a Kijin `.nn` on KJFEAT1 records (spec sections 4, 5, 7).

Reproduces the C++ arithmetic:
  acc[j]  = int16( ft_bias[j] + sum_f ft_weight[f][j] )   (wrapping int16)
  a0      = clamp(acc, 0, 127)            -> [us(256), them(256)]
  a1      = clamp((l1_bias + l1_w . a0) >> 6, 0, 127)     (arithmetic shift)
  a2      = clamp((l2_bias + l2_w . a1) >> 6, 0, 127)
  raw     = out_bias + out_w . a2
  eval_cp = raw * 600 / 8128  (int64, truncating toward zero)

Uses the `us` / `them` lists exactly as written in the dump (no dedup, no map).
Evals (side to move, cp) are printed one per line to stdout (or --out), stats to stderr.

    py -3.12 tools/nnue/qsim.py networks/kijin_nn_g01.nn parity.kjfeat --n 1000 > py_evals.txt
    py -3.12 tools/nnue/qsim.py networks/kijin_nn_g01.nn data/train/gen01.kjfeat --n 20000 \
        --pt networks/kijin_nn_g01_best.pt --quiet       # quantization loss only
"""
from __future__ import annotations

import argparse
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import EVAL_SCALE, NN2_MAGIC, NN_MAGIC, OUT_DEN, RESIDUAL_CLAMP  # noqa: E402
from kjfeat import read_raw  # noqa: E402


def load_nn(path: str) -> dict:
    blob = open(path, "rb").read()
    if blob[:8] not in (NN_MAGIC, NN2_MAGIC):
        raise ValueError(f"{path}: bad magic {blob[:8]!r}")
    body, (chk,) = blob[:-4], np.frombuffer(blob[-4:], "<u4")
    calc = int(np.frombuffer(body, np.uint8).sum(dtype=np.uint64)) & 0xFFFFFFFF
    if calc != int(chk):
        raise ValueError(f"{path}: checksum mismatch {calc} != {int(chk)}")
    nf, ft, l1, l2 = (int(x) for x in np.frombuffer(blob, "<u4", 4, 8))
    off = 24
    net = {}

    def take(name, dt, shape):
        nonlocal off
        cnt = int(np.prod(shape))
        arr = np.frombuffer(blob, dt, cnt, off).reshape(shape)
        off += cnt * np.dtype(dt).itemsize
        net[name] = arr

    take("ft_bias", "<i2", (ft,)); take("ft_weight", "<i2", (nf, ft))
    take("l1_bias", "<i4", (l1,)); take("l1_weight", "i1", (l1, 2 * ft))
    take("l2_bias", "<i4", (l2,)); take("l2_weight", "i1", (l2, l1))
    take("out_bias", "<i4", (1,)); take("out_weight", "i1", (1, l2))
    if off != len(blob) - 4:
        raise ValueError(f"{path}: size mismatch (parsed {off}, file {len(blob) - 4})")
    net["dims"] = (nf, ft, l1, l2)
    net["residual"] = blob[:8] == NN2_MAGIC
    return net


def _trunc_div(a: np.ndarray, b: int) -> np.ndarray:
    """int64 division truncating toward zero (C/C++ semantics)."""
    q = np.abs(a) // b
    return np.where(a < 0, -q, q)


def qeval(net: dict, payload, start, n, chunk: int = 512):
    """Integer evals for records (payload/start/n from kjfeat.read_raw)."""
    ftw = net["ft_weight"].astype(np.int32)
    ftb = net["ft_bias"].astype(np.int32)
    w1 = net["l1_weight"].astype(np.int64); b1 = net["l1_bias"].astype(np.int64)
    w2 = net["l2_weight"].astype(np.int64); b2 = net["l2_bias"].astype(np.int64)
    wo = net["out_weight"].astype(np.int64); bo = net["out_bias"].astype(np.int64)
    R = len(n)
    out = np.empty(R, dtype=np.int64)
    overflow = 0
    for c0 in range(0, R, chunk):
        st, nn_ = start[c0:c0 + chunk], n[c0:c0 + chunk].astype(np.int64)
        accs = []
        for side in (0, 1):  # 0 = us, 1 = them
            # feature list of each record for this side
            seg0 = st + side * nn_
            L = int(nn_.sum())
            rec_of = np.repeat(np.arange(len(nn_)), nn_)
            within = np.arange(L) - np.repeat(np.cumsum(nn_) - nn_, nn_)
            feats = payload[seg0[rec_of] + within].astype(np.int64)
            acc = np.zeros((len(nn_), ftw.shape[1]), dtype=np.int32)
            nz = nn_ > 0
            if L:
                seg_start = (np.cumsum(nn_) - nn_)[nz]
                acc[nz] = np.add.reduceat(ftw[feats], seg_start, axis=0)
            acc += ftb
            wrapped = ((acc + 32768) & 0xFFFF) - 32768        # int16 wrap-around
            overflow += int((wrapped != acc).sum())
            accs.append(np.clip(wrapped, 0, 127))
        a0 = np.concatenate(accs, axis=1).astype(np.int64)    # [B, 512]
        a1 = np.clip((a0 @ w1.T + b1) >> 6, 0, 127)
        a2 = np.clip((a1 @ w2.T + b2) >> 6, 0, 127)
        raw = (a2 @ wo.T + bo)[:, 0]
        out[c0:c0 + chunk] = _trunc_div(raw * EVAL_SCALE, OUT_DEN)
    return out, overflow


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("net")
    ap.add_argument("data", help="KJFEAT1 file")
    ap.add_argument("--n", type=int, default=None, help="first N records (default all)")
    ap.add_argument("--out", default=None, help="write evals here instead of stdout")
    ap.add_argument("--pt", default=None, help="checkpoint: report float-model vs qsim difference")
    ap.add_argument("--quiet", action="store_true", help="do not print evals")
    a = ap.parse_args()

    net = load_nn(a.net)
    score, result, n, payload, start, hce = read_raw(a.data, a.n)
    nn_cp, overflow = qeval(net, payload, start, n)
    if net["residual"]:
        # spec 8b: eval = clamp(HCE + nnue_cp, +-28999); HCE comes from the KJFEAT2 record
        from kjfeat import file_version
        if file_version(a.data) != 2:
            sys.exit("KJNNUE2 (residual) net needs KJFEAT2 data with the hce field")
        ev = np.clip(hce.astype(np.int64) + nn_cp, -RESIDUAL_CLAMP, RESIDUAL_CLAMP)
    else:
        ev = nn_cp
    print(f"[qsim] net={a.net} {'KJNNUE2 residual' if net['residual'] else 'KJNNUE1'} dims={net['dims']} records={len(ev)} acc_int16_overflows={overflow} "
          f"mean|eval|={np.mean(np.abs(ev)):.1f} mean|eval-score|={np.mean(np.abs(ev - score)):.1f}",
          file=sys.stderr)
    if a.pt:
        import torch
        from model import load_checkpoint, raw_batch
        torch.set_num_threads(2)
        model, _ = load_checkpoint(a.pt, "cpu")
        model.eval()
        fl = []
        with torch.no_grad():
            for c0 in range(0, len(n), 4096):
                idx, off, B = raw_batch(payload, start[c0:c0 + 4096], n[c0:c0 + 4096].astype(np.int64), "cpu")
                fl.append(model(idx, off, B).double().numpy() * EVAL_SCALE)
        fl = np.concatenate(fl)
        if net["residual"]:
            fl = fl + hce
        d = np.abs(fl - ev)
        print(f"[qsim] float vs int: mean|diff|={d.mean():.2f} cp  p99={np.percentile(d, 99):.1f}  "
              f"max={d.max():.1f}  mean|float|={np.mean(np.abs(fl)):.1f}", file=sys.stderr)
    if not a.quiet:
        text = "\n".join(str(int(x)) for x in ev) + ("\n" if len(ev) else "")
        if a.out:
            with open(a.out, "w", encoding="ascii", newline="\n") as f:
                f.write(text)
        else:
            sys.stdout.write(text)


if __name__ == "__main__":
    main()
