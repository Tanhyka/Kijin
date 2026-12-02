"""Trainer for Kijin NNUE v1 (spec sections 3 and 9).

GTX 1060 (Pascal): FP32 eager only. The whole (deduplicated) dataset lives on
the GPU as int16 `us` indices + per-record start/len; `them` is derived via
the perspective map. CPU use is limited to 2 threads.

    py -3.12 tools/nnue/train.py data/train/gen01.kjfeat --k-file reports/nnue_k_g01.json \
        --out networks/kijin_nn_g01 --time-limit 40

Outputs: <out>_best.pt (best validation loss), <out>_last.pt (resume point,
with optimizer), <out>.log, reports/nnue_train_<name>.json (config, seed,
data stats, per-epoch curve).
"""
from __future__ import annotations

import argparse
import json
import math
import os
import sys
import time

import numpy as np
import torch

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, "tools"))
from kjfeat import load_dataset  # noqa: E402
from model import DeviceData, KijinNNUE, eval_cp, wdl_loss  # noqa: E402
from common import EVAL_SCALE  # noqa: E402


def window_must_stop() -> bool:
    try:
        import window  # tools/window.py
        return bool(window.must_stop())
    except Exception:
        return False


def split_blocks(n: int, val_frac: float, block: int, seed: int):
    """Validation = random blocks of consecutive records (neighbouring positions
    of one game stay on the same side of the split)."""
    nb = (n + block - 1) // block
    rng = np.random.default_rng(seed)
    nval = max(1, int(round(nb * val_frac)))
    vb = np.zeros(nb, dtype=bool)
    vb[rng.choice(nb, nval, replace=False)] = True
    is_val = np.repeat(vb, block)[:n]
    return np.flatnonzero(~is_val), np.flatnonzero(is_val)


def _corr(x: torch.Tensor, y: torch.Tensor) -> float:
    if len(x) < 2:
        return float("nan")
    x = x.double() - x.double().mean(); y = y.double() - y.double().mean()
    return float((x * y).sum() / (x.norm() * y.norm() + 1e-12))


@torch.no_grad()
def evaluate(model, data, ids, K, lams, batch, residual, hce_only=False):
    """Validation metrics. hce_only: the residual baseline (net output = 0, i.e. HCE alone).
    Returns ({lam: loss}, mean |eval-score| cp, corr(eval, score), corr on |score| < 300)."""
    model.eval()
    tot = {lam: 0.0 for lam in lams}
    abs_err = 0.0
    cnt = 0
    evs, scs = [], []
    for i in range(0, len(ids), batch):
        rec = ids[i:i + batch]
        idx, off, B, score, result, hce = data.batch(rec)
        out = torch.zeros(B, device=score.device) if hce_only else model(idx, off, B)
        h = hce if residual else None
        for lam in lams:
            tot[lam] += float(wdl_loss(out, score, result, K, lam, h)) * B
        ev = eval_cp(out, h)
        abs_err += float((ev - score).abs().sum())
        evs.append(ev); scs.append(score)
        cnt += B
    model.train()
    ev = torch.cat(evs); sc = torch.cat(scs)
    small = sc.abs() < 300
    return {lam: v / cnt for lam, v in tot.items()}, abs_err / cnt, _corr(ev, sc), _corr(ev[small], sc[small])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("inputs", nargs="+")
    ap.add_argument("--val-input", nargs="+", default=None,
                    help="held-out files (other games) used as the validation set; then all inputs are trained on")
    ap.add_argument("--train-range", default=None,
                    help="a:b - train only on records [a, b) of the concatenated inputs (after dedup), e.g. to drop old generations")
    ap.add_argument("--residual", choices=["auto", "on", "off"], default="auto",
                    help="spec 8b residual net (eval = HCE + net); auto = on for KJFEAT2 data")
    ap.add_argument("--out", required=True, help="prefix, e.g. networks/kijin_nn_g01")
    ap.add_argument("--k", type=float, default=None)
    ap.add_argument("--k-file", default=None)
    ap.add_argument("--batch", type=int, default=1024)
    ap.add_argument("--lr", type=float, default=5e-4)
    ap.add_argument("--dropout", type=float, default=0.0, help="dropout on FT activations (training only)")
    ap.add_argument("--qat", action="store_true", help="quantization-aware training (integer pipeline, STE)")
    ap.add_argument("--wd", type=float, default=0.0, help="AdamW decoupled weight decay on weight matrices (not biases)")
    ap.add_argument("--gamma", type=float, default=0.975, help="lr *= gamma per epoch")
    ap.add_argument("--epochs", type=int, default=400)
    ap.add_argument("--epoch-size", type=int, default=0, help="positions per epoch (0 = train set size)")
    ap.add_argument("--lambda-start", type=float, default=1.0)
    ap.add_argument("--lambda-end", type=float, default=1.0)
    ap.add_argument("--lambda-epochs", type=int, default=0, help="epochs for the lambda ramp (0 = --epochs)")
    ap.add_argument("--val-frac", type=float, default=0.02)
    ap.add_argument("--val-block", type=int, default=512)
    ap.add_argument("--patience", type=int, default=15, help="stop after N epochs without val improvement")
    ap.add_argument("--time-limit", type=float, default=0.0, help="minutes (0 = none)")
    ap.add_argument("--max-steps", type=int, default=0)
    ap.add_argument("--seed", type=int, default=20261202)
    ap.add_argument("--max-records", type=int, default=None)
    ap.add_argument("--max-abs-score", type=int, default=10000)
    ap.add_argument("--no-dedup", action="store_true")
    ap.add_argument("--resume", action="store_true", help="continue from <out>_last.pt")
    ap.add_argument("--device", default="cuda" if torch.cuda.is_available() else "cpu")
    ap.add_argument("--report", default=None, help="JSON report path (default reports/nnue_train_<name>.json)")
    a = ap.parse_args()

    torch.set_num_threads(2)
    torch.backends.cuda.matmul.allow_tf32 = False
    torch.backends.cudnn.allow_tf32 = False
    torch.manual_seed(a.seed)
    np.random.seed(a.seed & 0xFFFFFFFF)

    K = a.k
    if K is None and a.k_file:
        with open(a.k_file, encoding="utf-8") as f:
            K = float(json.load(f)["K"])
    if K is None:
        sys.exit("need --k or --k-file (run fit_k.py first)")

    name = os.path.basename(a.out)
    os.makedirs(os.path.dirname(os.path.abspath(a.out)) or ".", exist_ok=True)
    report_path = a.report or os.path.join(ROOT, "reports", f"nnue_train_{name}.json")
    logf = open(a.out + ".log", "a", encoding="utf-8")

    def log(msg):
        line = f"{time.strftime('%H:%M:%S')} {msg}"
        print(line, flush=True)
        logf.write(line + "\n"); logf.flush()

    log(f"=== train {name} args={vars(a)} K={K:.2f}")
    ds = load_dataset(a.inputs, dedup=not a.no_dedup, max_abs_score=a.max_abs_score,
                      max_records=a.max_records, log=log)
    dev = torch.device(a.device)
    data = DeviceData(ds, dev)
    residual = a.residual == "on" or (a.residual == "auto" and ds.version == 2)
    if residual and ds.version != 2:
        sys.exit("--residual on needs KJFEAT2 data (hce field)")
    if a.val_input:
        vds = load_dataset(a.val_input, dedup=not a.no_dedup, max_abs_score=a.max_abs_score, log=log)
        if vds.version != ds.version:
            sys.exit("validation files must have the same KJFEAT version as the training files")
        vdata = DeviceData(vds, dev)
        tr = torch.arange(data.size, device=dev)
        if a.train_range:
            lo, hi = (int(x) if x else None for x in a.train_range.split(":"))
            tr = tr[lo:hi]
        va = torch.arange(vdata.size, device=dev)
        val_stats = vds.stats
    else:
        vdata = data
        tr_np, va_np = split_blocks(data.size, a.val_frac, a.val_block, a.seed)
        tr = torch.from_numpy(tr_np).to(dev)
        va = torch.from_numpy(va_np).to(dev)
        val_stats = dict(split=f"{a.val_frac} of inputs, blocks of {a.val_block}")
    log(f"residual={residual} train={len(tr)} val={len(va)} ({'held-out files' if a.val_input else 'split'}) device={dev} "
        f"gpu_mem={torch.cuda.memory_allocated()/2**20 if dev.type == 'cuda' else 0:.0f} MiB")

    model = KijinNNUE().to(dev)
    model.ft_dropout = a.dropout
    model.qat = a.qat
    model.residual = residual
    if residual:
        model.zero_output()
    lams_eval = sorted({a.lambda_end, 1.0})
    base_l, base_abs, base_c, base_cs = evaluate(model, vdata, va, K, lams_eval, 16384, residual, hce_only=True)
    baseline = dict(val=base_l[a.lambda_end], val_l1=base_l[1.0], val_abs_cp=base_abs, corr=base_c, corr_small=base_cs)
    log(f"baseline ({'HCE alone' if residual else 'eval = 0'}): val@{a.lambda_end} {baseline['val']:.6f} "
        f"val@1 {baseline['val_l1']:.6f} |eval-score| {base_abs:.1f}cp corr {base_c:.4f} corr|s|<300 {base_cs:.4f}")
    decay = [model.ft_w, model.l1.weight, model.l2.weight, model.out.weight]
    rest = [p for p in model.parameters() if all(p is not q for q in decay)]
    opt = torch.optim.AdamW([dict(params=decay, weight_decay=a.wd), dict(params=rest, weight_decay=0.0)], lr=a.lr)
    sched = torch.optim.lr_scheduler.ExponentialLR(opt, gamma=a.gamma)
    epoch0, best_val, best_epoch, curve, steps = 0, math.inf, -1, [], 0
    last_path, best_path = a.out + "_last.pt", a.out + "_best.pt"
    if a.resume and os.path.exists(last_path):
        ck = torch.load(last_path, map_location=dev, weights_only=False)
        model.load_state_dict(ck["model"]); opt.load_state_dict(ck["opt"]); sched.load_state_dict(ck["sched"])
        epoch0, best_val, best_epoch = ck["epoch"] + 1, ck["best_val"], ck["best_epoch"]
        curve, steps = ck.get("curve", []), ck.get("steps", 0)
        torch.set_rng_state(ck["rng_cpu"].cpu())
        if dev.type == "cuda" and ck.get("rng_cuda") is not None:
            torch.cuda.set_rng_state(ck["rng_cuda"].cpu())
        log(f"resumed from {last_path} at epoch {epoch0}, best_val={best_val:.6f} (epoch {best_epoch})")

    epoch_size = a.epoch_size or len(tr)
    lam_epochs = a.lambda_epochs or a.epochs
    meta = dict(K=K, spec="reports/nnue_v1_spec.md", data=ds.stats, args=vars(a), residual=residual)

    def save(path, epoch, with_opt):
        ck = dict(model=model.state_dict(), epoch=epoch, best_val=best_val, best_epoch=best_epoch,
                  curve=curve, steps=steps, **meta)
        if with_opt:
            ck.update(opt=opt.state_dict(), sched=sched.state_dict(), rng_cpu=torch.get_rng_state(),
                      rng_cuda=torch.cuda.get_rng_state() if dev.type == "cuda" else None)
        torch.save(ck, path + ".tmp")
        os.replace(path + ".tmp", path)

    def write_report(stop_reason):
        rep = dict(name=name, date=time.strftime("%Y-%m-%d %H:%M"), seed=a.seed, K=K,
                   config=vars(a), data=ds.stats, val_data=val_stats, residual=residual, baseline=baseline,
                   train_records=int(len(tr)), val_records=int(len(va)),
                   best_val=best_val, best_epoch=best_epoch, steps=steps, stop_reason=stop_reason,
                   curve=curve, best_checkpoint=best_path)
        os.makedirs(os.path.dirname(report_path), exist_ok=True)
        with open(report_path, "w", encoding="utf-8") as f:
            json.dump(rep, f, indent=2)

    t_start = time.time()
    stop_reason = "epochs"
    pos_in_perm, perm = 0, None
    for epoch in range(epoch0, a.epochs):
        lam = a.lambda_start + (a.lambda_end - a.lambda_start) * min(1.0, epoch / max(1, lam_epochs - 1))
        t0 = time.time()
        loss_sum = torch.zeros((), device=dev)
        nb = 0
        done = 0
        while done < epoch_size:
            if perm is None or pos_in_perm >= len(perm):
                perm = tr[torch.randperm(len(tr), device=dev)]
                pos_in_perm = 0
            rec = perm[pos_in_perm:pos_in_perm + a.batch]
            pos_in_perm += len(rec)
            done += len(rec)
            idx, off, B, score, result, hce = data.batch(rec)
            out = model(idx, off, B)
            loss = wdl_loss(out, score, result, K, lam, hce if residual else None)
            opt.zero_grad(set_to_none=True)
            loss.backward()
            opt.step()
            model.clip_weights()
            loss_sum += loss.detach()
            nb += 1
            steps += 1
            if a.max_steps and steps >= a.max_steps:
                break
        train_loss = float(loss_sum) / max(nb, 1)
        vl, vabs, vc, vcs = evaluate(model, vdata, va, K, sorted({lam, a.lambda_end, 1.0}), 16384, residual)
        val_sel = vl[a.lambda_end]   # model selection always at the final lambda
        dt = time.time() - t0
        improved = val_sel < best_val
        if improved:
            best_val, best_epoch = val_sel, epoch
            save(best_path, epoch, with_opt=False)
        lr_now = opt.param_groups[0]["lr"]
        curve.append(dict(epoch=epoch, steps=steps, lr=lr_now, lam=round(lam, 4), train=train_loss,
                          val=vl[lam], val_sel=val_sel, val_l1=vl[1.0], val_abs_cp=vabs, corr=vc, corr_small=vcs, sec=round(dt, 1)))
        log(f"ep {epoch:4d} steps {steps:7d} lr {lr_now:.2e} lam {lam:.3f} train {train_loss:.6f} "
            f"val {vl[lam]:.6f} val@{a.lambda_end} {val_sel:.6f} val@1 {vl[1.0]:.6f} |eval-score| {vabs:6.1f}cp corr {vc:.4f} corr|s|<300 {vcs:.4f} "
            f"{dt:5.1f}s{' *' if improved else ''}")
        sched.step()
        save(last_path, epoch, with_opt=True)
        write_report("running")
        elapsed = (time.time() - t_start) / 60
        if a.max_steps and steps >= a.max_steps:
            stop_reason = "max_steps"; break
        if epoch - best_epoch >= a.patience:
            stop_reason = f"patience({a.patience})"; break
        if a.time_limit and elapsed + dt / 60 > a.time_limit:
            stop_reason = f"time_limit({a.time_limit} min)"; break
        if window_must_stop():
            stop_reason = "window closed"; break
    write_report(stop_reason)
    log(f"done: {stop_reason}; best val {best_val:.6f} at epoch {best_epoch}; "
        f"{(time.time()-t_start)/60:.1f} min; best={best_path}; report={report_path}")


if __name__ == "__main__":
    main()
