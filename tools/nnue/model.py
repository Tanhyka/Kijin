"""Float model of Kijin NNUE v1 (spec section 3) and GPU batch builder."""
from __future__ import annotations

import math
import os
import sys

import numpy as np
import torch
import torch.nn as nn
import torch.nn.functional as F

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import (EVAL_SCALE, FT_CLIP, FT_OUT, FT_Q, L1_OUT, L2_OUT, N_FEATURES,  # noqa: E402
                    OUT_DEN, PERSPECTIVE_MAP, W_CLIP, W_Q)


def _ste_round(x):
    return x + (torch.round(x) - x).detach()


def _ste_floor(x):
    return x + (torch.floor(x) - x).detach()


class KijinNNUE(nn.Module):
    def __init__(self):
        super().__init__()
        self.ft_w = nn.Parameter(torch.empty(N_FEATURES, FT_OUT))
        self.ft_b = nn.Parameter(torch.empty(FT_OUT))
        self.l1 = nn.Linear(2 * FT_OUT, L1_OUT)
        self.l2 = nn.Linear(L1_OUT, L2_OUT)
        self.out = nn.Linear(L2_OUT, 1)
        self.ft_dropout = 0.0   # training-only regularizer on the 512 FT activations (no effect on export)
        self.qat = False        # quantization-aware forward (see _forward_qat)
        self.residual = False   # spec 8b: output is a correction added to HCE
        self.reset_parameters()

    def reset_parameters(self):
        # nnue-pytorch: FT weight and bias uniform +-sqrt(1/N_inputs); dense
        # layers keep the PyTorch default; output bias zero.
        sigma = math.sqrt(1.0 / N_FEATURES)
        with torch.no_grad():
            self.ft_w.uniform_(-sigma, sigma)
            self.ft_b.uniform_(-sigma, sigma)
            self.l1.reset_parameters()
            self.l2.reset_parameters()
            self.out.reset_parameters()
            self.out.bias.zero_()

    @torch.no_grad()
    def zero_output(self):
        """Residual net start (spec 8b): OUT weights and bias = 0, so the model equals HCE."""
        self.out.weight.zero_()
        self.out.bias.zero_()

    def forward(self, idx: torch.Tensor, offsets: torch.Tensor, batch: int) -> torch.Tensor:
        """idx/offsets describe 2*batch bags: bags [0, batch) = us, [batch, 2*batch) = them.
        Returns the float output (cp = output * 600), shape [batch]."""
        if self.qat:
            return self._forward_qat(idx, offsets, batch)
        acc = F.embedding_bag(idx, self.ft_w, offsets, mode="sum") + self.ft_b
        x = torch.cat([acc[:batch], acc[batch:]], dim=1).clamp(0.0, 1.0)
        if self.training and self.ft_dropout > 0:
            x = F.dropout(x, self.ft_dropout, training=True)
        x = self.l1(x).clamp(0.0, 1.0)
        x = self.l2(x).clamp(0.0, 1.0)
        return self.out(x).squeeze(1)

    def _forward_qat(self, idx, offsets, batch):
        """Quantization-aware forward: the integer pipeline of spec section 4 in
        float32 (all intermediate values are exact integers < 2^24), with
        straight-through rounding. Equals qsim up to the final cp truncation."""
        acc = F.embedding_bag(idx, _ste_round(self.ft_w * FT_Q), offsets, mode="sum") + _ste_round(self.ft_b * FT_Q)
        x = torch.cat([acc[:batch], acc[batch:]], dim=1).clamp(0.0, FT_Q)
        if self.training and self.ft_dropout > 0:
            x = F.dropout(x, self.ft_dropout, training=True)
        for layer in (self.l1, self.l2):
            z = x @ _ste_round(layer.weight * W_Q).t() + _ste_round(layer.bias * OUT_DEN)
            x = _ste_floor(z / W_Q).clamp(0.0, FT_Q)
        raw = x @ _ste_round(self.out.weight * W_Q).t() + _ste_round(self.out.bias * OUT_DEN)
        return raw.squeeze(1) / OUT_DEN

    @torch.no_grad()
    def clip_weights(self):
        self.ft_w.clamp_(-FT_CLIP, FT_CLIP)
        self.ft_b.clamp_(-FT_CLIP, FT_CLIP)
        for layer in (self.l1, self.l2, self.out):
            layer.weight.clamp_(-W_CLIP, W_CLIP)


class DeviceData:
    """Training store resident on one device (GPU if it fits).

    Only `us` indices are stored; `them` = PERSPECTIVE_MAP[us] is built per batch.
    """

    def __init__(self, ds, device: torch.device):
        self.device = device
        self.flat = torch.from_numpy(ds.flat.astype(np.int16)).to(device)      # values < 6736
        self.start = torch.from_numpy(ds.start).to(device)
        self.n = torch.from_numpy(ds.n.astype(np.int64)).to(device)
        self.score = torch.from_numpy(ds.score.astype(np.float32)).to(device)
        self.result = torch.from_numpy(ds.result.astype(np.float32)).to(device)
        hce = ds.hce if ds.hce is not None else np.zeros(len(ds.n), np.int16)
        self.hce = torch.from_numpy(hce.astype(np.float32)).to(device)
        self.pmap = torch.from_numpy(PERSPECTIVE_MAP).to(device)
        self.size = len(ds.n)

    def batch(self, rec: torch.Tensor):
        """rec: int64 record ids on self.device -> (idx, offsets, B, score, result, hce)."""
        st = self.start[rec]
        ln = self.n[rec]
        cs = torch.cumsum(ln, 0)
        tot = int(cs[-1])
        base = st - (cs - ln)
        pos = torch.arange(tot, device=self.device) + torch.repeat_interleave(base, ln, output_size=tot)
        us = self.flat[pos].long()
        them = self.pmap[us]
        idx = torch.cat([us, them])
        off_us = cs - ln
        offsets = torch.cat([off_us, off_us + tot])
        return idx, offsets, len(rec), self.score[rec], self.result[rec], self.hce[rec]


def raw_batch(payload: np.ndarray, start: np.ndarray, n: np.ndarray, device):
    """Batch from exact KJFEAT1 records (us and them as written by C++)."""
    R = len(n)
    L = int(2 * n.sum())
    rec_of = np.repeat(np.arange(R), 2 * n)
    seg = start[rec_of] + (np.arange(L) - np.repeat(np.cumsum(2 * n) - 2 * n, 2 * n))
    vals = payload[seg].astype(np.int64)
    pos_in = np.arange(L) - np.repeat(np.cumsum(2 * n) - 2 * n, 2 * n)
    is_us = pos_in < n[rec_of]
    us = vals[is_us]
    them = vals[~is_us]
    off = np.zeros(R, dtype=np.int64)
    np.cumsum(n[:-1], out=off[1:])
    idx = torch.from_numpy(np.concatenate([us, them])).to(device)
    offsets = torch.from_numpy(np.concatenate([off, off + len(us)])).to(device)
    return idx, offsets, R


def eval_cp(out: torch.Tensor, hce: torch.Tensor | None) -> torch.Tensor:
    """Final eval in cp: plain net = out*600; residual net (spec 8b) = hce + out*600."""
    e = out * EVAL_SCALE
    return e if hce is None else e + hce


def wdl_loss(out: torch.Tensor, score: torch.Tensor, result: torch.Tensor, K: float, lam: float,
             hce: torch.Tensor | None = None):
    """Spec section 9 / 8b: p = sigmoid(eval/K) with eval = [hce +] out*600,
    t = lam*sigmoid(score/K) + (1-lam)*(result+1)/2, loss = mean |p - t|^2.5."""
    p = torch.sigmoid(eval_cp(out, hce) / K)
    t = lam * torch.sigmoid(score / K) + (1.0 - lam) * (result + 1.0) * 0.5
    return (p - t).abs().pow(2.5).mean()


def load_checkpoint(path: str, device="cpu") -> tuple[KijinNNUE, dict]:
    ck = torch.load(path, map_location=device, weights_only=False)
    m = KijinNNUE().to(device)
    m.load_state_dict(ck["model"])
    m.qat = bool(ck.get("args", {}).get("qat", False))
    m.residual = bool(ck.get("residual", False))
    return m, ck
