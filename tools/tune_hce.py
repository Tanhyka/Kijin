"""Tune Kijin's linear HCE weights (Kijinengine/engine/src/eval.cpp EVW) on self-play data.

Input: data/train/<name>_features.txt from `kijin features` lines: "score result f0 .. f{EVAL_NW-1}"
(score: search cp from the side to move; result: 1 win / 0 draw / -1 loss for the side to move).

1. Fit the sigmoid scale K: sigmoid(score / K) ~ result (least squares).
2. Tune EVW with the elmo loss: cross entropy of sigmoid(eval / K) against
   t = (1 - lam) * result01 + lam * sigmoid(score / K), with an L2 pull towards the current weights.
   CPU only (torch L-BFGS). Validation: --val files if given (e.g. features of the last 10 % of the
   self-play files), else the last 10 % of rows (later files = other games).
   --freeze-from N keeps weights [N..) at their current values (control runs: re-tune only the old terms).

Usage: py -3.12 -I tools/tune_hce.py [--data data/train/gen0_features.txt] [--val ...] [--lam 0.33] [--l2 1e-4]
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
         ["kzone_own", "hand_types"] +
         ["ks_kattack2", "ks_safechk_near", "ks_safechk_far", "ks_hand18_undef2", "ks_kattack2_sq"] +
         [f"ks_tab{i}" for i in range(16)])


def current_weights():
    src = (ROOT / "Kijinengine" / "engine" / "src" / "eval.cpp").read_text(encoding="utf8")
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
    ap.add_argument("--val", nargs="*", default=[])
    ap.add_argument("--freeze-from", type=int, default=None)
    ap.add_argument("--threads", type=int, default=2)
    ap.add_argument("--tag", default="")
    ap.add_argument("--model-k", type=float, default=None)
    a = ap.parse_args()
    torch.set_num_threads(a.threads)
    t0 = time.time()

    def load(paths):
        out = []
        for p in paths:
            cache = pathlib.Path(str(p) + ".npy")  # binary cache next to the text file
            if cache.exists() and cache.stat().st_mtime >= pathlib.Path(p).stat().st_mtime:
                out.append(np.load(cache))
            else:
                x = np.loadtxt(p, dtype=np.float32)
                np.save(cache, x)
                out.append(x)
        return np.concatenate(out).astype(np.float64)

    raw = load(a.data)
    n_train_raw = len(raw)
    if a.val:
        raw = np.concatenate([raw, load(a.val)])
    score, result, F = raw[:, 0], raw[:, 1], raw[:, 2:]
    keep = np.abs(score) < a.max_score
    split = int(keep[:n_train_raw].sum()) if a.val else None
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
    # --model-k: scale of the eval sigmoid. Default = the data's K; a fixed value keeps the eval in the
    # centipawn scale the search margins were tuned for (the labels still use the data's K).
    model_k = a.model_k if a.model_k else best_k
    print(f"model K = {model_k}", flush=True)

    w0 = current_weights()
    if split is None:
        split = int(n * 0.9)
    assert F.shape[1] == len(w0), (F.shape, len(w0))
    Ft, Fv = torch.tensor(F[:split]), torch.tensor(F[split:])
    tgt = (1 - a.lam) * r01 + a.lam / (1 + np.exp(-score / best_k))
    Tt, Tv = torch.tensor(tgt[:split]), torch.tensor(tgt[split:])
    scale = torch.tensor(np.maximum(np.abs(w0), 10.0))  # optimise w / scale (similar magnitudes; new zero weights start at 0)
    w0t = torch.tensor(w0)
    u = (w0t / scale).clone().requires_grad_(True)
    mask = torch.ones(len(w0), dtype=torch.float64)
    if a.freeze_from is not None:
        mask[a.freeze_from:] = 0.0
    u0 = (w0t / scale).clone()

    def loss_on(Fm, T, w):
        p = torch.sigmoid((Fm @ w) / model_k).clamp(1e-9, 1 - 1e-9)
        return -(T * torch.log(p) + (1 - T) * torch.log(1 - p)).mean()

    def weights():
        return (u * mask + u0 * (1 - mask)) * scale

    def total():
        w = weights()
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
    w = weights().detach().numpy()
    wi = np.rint(w).astype(int)
    with torch.no_grad():
        wt = torch.tensor(wi.astype(np.float64))
        tr1, va1 = float(loss_on(Ft, Tt, wt)), float(loss_on(Fv, Tv, wt))
    print(f"after:  train {tr1:.5f} val {va1:.5f}", flush=True)
    for nm, o, x in zip(NAMES, w0.astype(int), wi):
        print(f"  {nm:16s} {o:6d} -> {x:6d}")
    print("C array:", ", ".join(str(x) for x in wi))
    out = ROOT / "reports" / f"tune_hce_{time.strftime('%Y%m%d_%H%M')}{a.tag}.json"
    out.write_text(json.dumps({"data": a.data, "val": a.val, "freeze_from": a.freeze_from, "rows": n, "train_rows": split, "K": best_k, "model_K": model_k, "lam": a.lam, "l2": a.l2,
                               "loss_before": {"train": tr0, "val": va0}, "loss_after": {"train": tr1, "val": va1},
                               "names": NAMES, "old": w0.astype(int).tolist(), "new": wi.tolist()}, indent=1),
                   encoding="utf8")
    print("->", out)


if __name__ == "__main__":
    main()
