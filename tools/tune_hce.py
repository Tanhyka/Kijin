"""Tune Kijin's linear HCE weights (engine/src/eval.cpp EVW) on self-play data.

Input: data/train/<name>_features.txt from `kijin features` lines: "score result f0 .. f30"
(score: search cp from the side to move; result: 1 win / 0 draw / -1 loss for the side to move).

1. Fit the sigmoid scale K: sigmoid(score / K) ~ result (least squares).
2. Tune EVW with the elmo loss: cross entropy of sigmoid(eval / K) against
   t = (1 - lam) * result01 + lam * sigmoid(score / K), with an L2 pull towards the current weights.
   CPU only (torch L-BFGS). The last 10 % of rows (later files = other games) is the validation set.

Usage: py -3.12 -I tools/tune_hce.py [--data data/train/gen0_features.txt] [--lam 0.33] [--l2 1e-4]
Writes reports/tune_hce_<date>.json (old/new weights, K, losses); prints the C array.
"""
import argparse, json, pathlib, re, time
import numpy as np
import torch

ROOT = pathlib.Path(__file__).resolve().parents[1]
NAMES = ([f"top_{t}" for t in "TSKXLPB"] + [f"under_{t}" for t in "TSKXLPB"] + [f"hand_{t}" for t in "TSKXLPB"] +
         ["res_L", "res_P", "mobility", "d_kattack", "d_attsq", "d_hand_holes", "d_hand_attsq", "d_few_esc",
          "d_few_esc_hand", "tempo"] +
         [f"rank_{t}{r}" for t in "TSKXLPB" for r in range(9)] + [f"face_{t}" for t in "TSKXB"] +
         ["kzone_own", "hand_types"])


def current_weights():
    src = (ROOT / "engine" / "src" / "eval.cpp").read_text(encoding="utf8")
    body = src[src.index("int EVW[EVAL_NW] = {"):]
    body = body[body.index("{") + 1: body.index("};")]
    body = re.sub(r"//[^\n]*", "", body)
    w = [int(x) for x in re.findall(r"-?\d+", body)]
    assert len(w) == len(NAMES), len(w)
    return np.array(w, dtype=np.float64)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--data", nargs="+", default=[str(ROOT / "data" / "train" / "gen0_features.txt")])
    ap.add_argument("--lam", type=float, default=0.33)
    ap.add_argument("--l2", type=float, default=1e-4)
    ap.add_argument("--max-score", type=int, default=3000)
    ap.add_argument("--iters", type=int, default=200)
    a = ap.parse_args()
    t0 = time.time()
    raw = np.concatenate([np.loadtxt(p, dtype=np.float64) for p in a.data])
    score, result, F = raw[:, 0], raw[:, 1], raw[:, 2:]
    keep = np.abs(score) < a.max_score
    score, result, F = score[keep], result[keep], F[keep]
    n = len(score)
    r01 = (result + 1) / 2
    print(f"rows {len(raw)} kept {n} ({time.time() - t0:.0f}s load)", flush=True)

    # 1. K
    best_k, best_e = None, 1e9
    for k in np.arange(50, 1500, 10):
        e = np.mean((1 / (1 + np.exp(-score / k)) - r01) ** 2)
        if e < best_e:
            best_k, best_e = float(k), float(e)
    print(f"K = {best_k} (mse {best_e:.5f})", flush=True)

    w0 = current_weights()
    split = int(n * 0.9)
    Ft, Fv = torch.tensor(F[:split]), torch.tensor(F[split:])
    tgt = (1 - a.lam) * r01 + a.lam / (1 + np.exp(-score / best_k))
    Tt, Tv = torch.tensor(tgt[:split]), torch.tensor(tgt[split:])
    scale = torch.tensor(np.maximum(np.abs(w0), 10.0))  # optimise w / scale (similar magnitudes; new zero weights start at 0)
    w0t = torch.tensor(w0)
    u = (w0t / scale).clone().requires_grad_(True)

    def loss_on(Fm, T, w):
        p = torch.sigmoid((Fm @ w) / best_k).clamp(1e-9, 1 - 1e-9)
        return -(T * torch.log(p) + (1 - T) * torch.log(1 - p)).mean()

    def total():
        w = u * scale
        return loss_on(Ft, Tt, w) + a.l2 * (((w - w0t) / scale) ** 2).sum()

    with torch.no_grad():
        tr0, va0 = float(loss_on(Ft, Tt, w0t)), float(loss_on(Fv, Tv, w0t))
    print(f"before: train {tr0:.5f} val {va0:.5f}", flush=True)
    opt = torch.optim.LBFGS([u], lr=0.5, max_iter=a.iters, line_search_fn="strong_wolfe")

    def closure():
        opt.zero_grad()
        l = total()
        l.backward()
        return l

    opt.step(closure)
    w = (u * scale).detach().numpy()
    wi = np.rint(w).astype(int)
    with torch.no_grad():
        wt = torch.tensor(wi.astype(np.float64))
        tr1, va1 = float(loss_on(Ft, Tt, wt)), float(loss_on(Fv, Tv, wt))
    print(f"after:  train {tr1:.5f} val {va1:.5f}", flush=True)
    for nm, o, x in zip(NAMES, w0.astype(int), wi):
        print(f"  {nm:16s} {o:6d} -> {x:6d}")
    print("C array:", ", ".join(str(x) for x in wi))
    out = ROOT / "reports" / f"tune_hce_{time.strftime('%Y%m%d_%H%M')}.json"
    out.write_text(json.dumps({"data": a.data, "rows": n, "K": best_k, "lam": a.lam, "l2": a.l2,
                               "loss_before": {"train": tr0, "val": va0}, "loss_after": {"train": tr1, "val": va1},
                               "names": NAMES, "old": w0.astype(int).tolist(), "new": wi.tolist()}, indent=1),
                   encoding="utf8")
    print("->", out)


if __name__ == "__main__":
    main()
