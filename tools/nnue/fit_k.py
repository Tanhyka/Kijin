"""Fit the WDL sigmoid scale K (cp) on KJFEAT1 data (research A12).

Scores are bucketed (default 16 cp), the win rate (result+1)/2 per bucket is
fitted with sigmoid(score / K) using curve_fit with sigma = 1/count (as in
nnue-pytorch perf_sigmoid_fitter.py). A per-record maximum-likelihood K is
printed for reference. Result goes to a JSON file read by train.py (--k-file).

    py -3.12 tools/nnue/fit_k.py data/train/gen01.kjfeat --out reports/nnue_k_g01.json
"""
from __future__ import annotations

import argparse
import json
import os
import sys
import time

import numpy as np
from scipy.optimize import curve_fit, minimize_scalar

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from kjfeat import load_dataset  # noqa: E402


def sigmoid_k(x, K):
    return 1.0 / (1.0 + np.exp(-x / K))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("inputs", nargs="+")
    ap.add_argument("--bucket", type=int, default=16)
    ap.add_argument("--range", type=int, default=2000, help="use buckets with |score| <= range")
    ap.add_argument("--min-count", type=int, default=20)
    ap.add_argument("--no-dedup", action="store_true")
    ap.add_argument("--out", default=None)
    a = ap.parse_args()

    ds = load_dataset(a.inputs, dedup=not a.no_dedup, verify_them=True)
    s = ds.score.astype(np.float64)
    perf = (ds.result.astype(np.float64) + 1.0) * 0.5
    b = np.round(s / a.bucket).astype(np.int64)
    sel = np.abs(b * a.bucket) <= a.range
    keys, inv, cnt = np.unique(b[sel], return_inverse=True, return_counts=True)
    wins = np.bincount(inv, weights=perf[sel])
    ok = cnt >= a.min_count
    x = keys[ok] * a.bucket
    y = wins[ok] / cnt[ok]
    c = cnt[ok]
    (K,), _ = curve_fit(sigmoid_k, x.astype(np.float64), y, p0=[361.0], sigma=1.0 / c, method="dogbox")

    ss, pp = s[sel], perf[sel]

    def nll(k):
        q = np.clip(sigmoid_k(ss, k), 1e-9, 1 - 1e-9)
        return -np.mean(pp * np.log(q) + (1 - pp) * np.log(1 - q))

    K_mle = minimize_scalar(nll, bounds=(20.0, 5000.0), method="bounded").x
    draw = float(np.mean(ds.result == 0))
    res = dict(K=float(K), K_mle=float(K_mle), bucket=a.bucket, range=a.range,
               records=int(len(s)), used=int(sel.sum()), buckets=int(ok.sum()),
               draw_rate=draw, mean_abs_score=float(np.mean(np.abs(s))),
               dataset=ds.stats, date=time.strftime("%Y-%m-%d %H:%M"))
    print(f"K = {K:.1f} cp (bucket fit, sigma=1/count)   K_mle = {K_mle:.1f} cp   "
          f"records={len(s)} draws={100*draw:.1f}%")
    for lo in range(-a.range, a.range + 1, max(a.range // 8, a.bucket)):
        m = (x >= lo) & (x < lo + max(a.range // 8, a.bucket))
        if m.any():
            print(f"  score [{lo:6d},{lo + max(a.range // 8, a.bucket):6d}): n={int(c[m].sum()):8d} "
                  f"win={np.sum(y[m]*c[m])/np.sum(c[m]):.3f} fit={np.sum(sigmoid_k(x[m], K)*c[m])/np.sum(c[m]):.3f}")
    if a.out:
        os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
        with open(a.out, "w", encoding="utf-8") as f:
            json.dump(res, f, indent=2)
        print(f"wrote {a.out}")


if __name__ == "__main__":
    main()
