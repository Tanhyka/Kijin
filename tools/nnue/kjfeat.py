"""KJFEAT1 reader / writer (spec section 6).

File layout (little endian):
    char[8] "KJFEAT1\n"
    repeated: i16 score | i8 result | u8 n | u16 us[n] | u16 them[n]

Two consumers:
  * iter_chunks / read_raw: exact records (us and them as written by C++),
    used by qsim for parity.
  * load_dataset: training store. Keeps only the `us` indices (flat u16 +
    per-record start), because them == PERSPECTIVE_MAP[us] as a multiset
    (spec section 1). This is verified for every record while loading; a
    mismatch aborts, since it means C++ and the spec disagree.
"""
from __future__ import annotations

import os
import sys
import time
from dataclasses import dataclass

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import FEAT2_MAGIC, FEAT_MAGIC, HASH_TABLE, N_FEATURES, PERSPECTIVE_MAP  # noqa: E402

CHUNK_BYTES = 64 << 20


@dataclass
class Chunk:
    score: np.ndarray    # int16 [R]
    result: np.ndarray   # int8  [R]
    n: np.ndarray        # int64 [R]
    payload: np.ndarray  # uint16, per record: us[n] then them[n]
    start: np.ndarray    # int64 [R], start of record in payload (= 2 * cumsum(n))
    hce: np.ndarray      # int16 [R] (KJFEAT2) or zeros (KJFEAT1)
    version: int         # 1 or 2


def _scan(buf: bytes, pos: int, end: int, limit: int, hdr: int) -> tuple[list[int], int]:
    """Find record start offsets in buf[pos:end]; stop at an incomplete record.
    hdr = header bytes per record (4 for KJFEAT1, 6 for KJFEAT2); n is its last byte."""
    out = []
    append = out.append
    while pos + hdr <= end and len(out) < limit:
        nxt = pos + hdr + 4 * buf[pos + hdr - 1]
        if nxt > end:
            break
        append(pos)
        pos = nxt
    return out, pos


def file_version(path: str) -> int:
    with open(path, "rb") as f:
        magic = f.read(8)
    if magic == FEAT_MAGIC:
        return 1
    if magic == FEAT2_MAGIC:
        return 2
    raise ValueError(f"{path}: bad magic {magic!r}")


def _i16(a, p):
    return (a[p].astype(np.uint16) | (a[p + 1].astype(np.uint16) << 8)).view(np.int16)


def iter_chunks(path: str, max_records: int | None = None, chunk_bytes: int = CHUNK_BYTES):
    """KJFEAT1: i16 score | i8 result | u8 n | u16 us[n] | u16 them[n]
    KJFEAT2: i16 score | i16 hce | i8 result | u8 n | u16 us[n] | u16 them[n]"""
    ver = file_version(path)
    hdr = 4 if ver == 1 else 6
    left = max_records if max_records is not None else 1 << 62
    with open(path, "rb") as f:
        f.read(8)
        carry = b""
        while left > 0:
            data = f.read(chunk_bytes)
            buf = carry + data
            if not buf:
                break
            offs, used = _scan(buf, 0, len(buf), left, hdr)
            if not offs:
                if not data:
                    raise ValueError(f"{path}: truncated record at end of file ({len(buf)} bytes left)")
                carry = buf
                continue
            a = np.frombuffer(buf, dtype=np.uint8, count=used)
            p = np.asarray(offs, dtype=np.int64)
            score = _i16(a, p)
            hce = _i16(a, p + 2) if ver == 2 else np.zeros(len(p), dtype=np.int16)
            result = a[p + hdr - 2].view(np.int8)
            n = a[p + hdr - 1].astype(np.int64)
            mask = np.ones(used, dtype=bool)
            for k in range(hdr):
                mask[p + k] = False
            payload = a[mask].view("<u2").astype(np.uint16)
            start = np.zeros(len(p), dtype=np.int64)
            np.cumsum(2 * n[:-1], out=start[1:])
            left -= len(p)
            yield Chunk(score.copy(), result.copy(), n, payload, start, hce.copy(), ver)
            carry = buf[used:]
            if not data and carry:
                if left > 0:
                    raise ValueError(f"{path}: truncated record at end of file")
                break


def _segment_sum(values: np.ndarray, starts: np.ndarray, lens: np.ndarray) -> np.ndarray:
    """Wrapped uint64 sum of values[starts[i] : starts[i] + lens[i]]."""
    c = np.zeros(len(values) + 1, dtype=np.uint64)
    np.cumsum(values, out=c[1:])
    return c[starts + lens] - c[starts]


def read_raw(path: str, max_records: int | None = None):
    """Exact records for parity: returns score, result, n, payload, start, hce."""
    sc, rs, ns, pls, sts, hs = [], [], [], [], [], []
    base = 0
    for ch in iter_chunks(path, max_records):
        sc.append(ch.score); rs.append(ch.result); ns.append(ch.n); hs.append(ch.hce)
        pls.append(ch.payload); sts.append(ch.start + base)
        base += len(ch.payload)
    if not sc:
        e = np.zeros(0, dtype=np.int64)
        return e.astype(np.int16), e.astype(np.int8), e, np.zeros(0, np.uint16), e, e.astype(np.int16)
    return (np.concatenate(sc), np.concatenate(rs), np.concatenate(ns),
            np.concatenate(pls), np.concatenate(sts), np.concatenate(hs))


@dataclass
class Dataset:
    score: np.ndarray    # int16 [R]
    result: np.ndarray   # int8 [R]
    n: np.ndarray        # int32 [R]
    start: np.ndarray    # int64 [R], start in flat
    flat: np.ndarray     # uint16, `us` indices only
    stats: dict
    hce: np.ndarray = None   # int16 [R]; zeros for KJFEAT1
    version: int = 1         # 2 if every input is KJFEAT2


def load_dataset(paths: list[str], dedup: bool = True, max_abs_score: int = 10000,
                 max_records: int | None = None, verify_them: bool = True, log=print) -> Dataset:
    t0 = time.time()
    sc, rs, ns, flats, hashes, hs = [], [], [], [], [], []
    versions = {file_version(p) for p in paths}
    if len(versions) > 1:
        raise ValueError(f'mixed KJFEAT1/KJFEAT2 inputs: {paths}')
    total = 0
    bad_them = 0
    bad_index = 0
    for path in paths:
        nrec_file = 0
        for ch in iter_chunks(path, None if max_records is None else max_records - total):
            R = len(ch.n)
            L = len(ch.payload)
            # position of every payload element inside its record
            rec_of = np.repeat(np.arange(R), 2 * ch.n)
            pos_in = np.arange(L, dtype=np.int64) - ch.start[rec_of]
            is_us = pos_in < ch.n[rec_of]
            us = ch.payload[is_us]
            them = ch.payload[~is_us]
            if us.size and (int(us.max()) >= N_FEATURES or int(them.max()) >= N_FEATURES):
                bad_index += int((us >= N_FEATURES).sum() + (them >= N_FEATURES).sum())
                raise ValueError(f"{path}: feature index >= {N_FEATURES}")
            ust = np.zeros(R, dtype=np.int64)
            np.cumsum(ch.n[:-1], out=ust[1:])
            h_us = _segment_sum(HASH_TABLE[us], ust, ch.n)
            if verify_them:
                h_mapped = _segment_sum(HASH_TABLE[PERSPECTIVE_MAP[us]], ust, ch.n)
                h_them = _segment_sum(HASH_TABLE[them], ust, ch.n)
                bad = h_mapped != h_them
                bad_them += int(bad.sum())
                if bad_them:
                    i = int(np.flatnonzero(bad)[0])
                    raise ValueError(
                        f"{path}: record {nrec_file + i}: them != PERSPECTIVE_MAP[us] "
                        f"(us={sorted(us[ust[i]:ust[i]+ch.n[i]].tolist())}, "
                        f"them={sorted(them[ust[i]:ust[i]+ch.n[i]].tolist())}); C++ dump disagrees with spec section 1")
            sc.append(ch.score); rs.append(ch.result); ns.append(ch.n.astype(np.int32)); hs.append(ch.hce)
            flats.append(us); hashes.append(h_us)
            total += R
            nrec_file += R
        log(f"[kjfeat] {path}: {nrec_file} records")
        if max_records is not None and total >= max_records:
            break
    score = np.concatenate(sc); result = np.concatenate(rs); n = np.concatenate(ns); hce = np.concatenate(hs)
    flat = np.concatenate(flats); h = np.concatenate(hashes)
    del sc, rs, ns, flats, hashes, hs
    raw = len(n)
    keep = np.ones(raw, dtype=bool)
    n_dup = 0
    if dedup:
        _, first = np.unique(h, return_index=True)
        keep[:] = False
        keep[first] = True
        n_dup = raw - int(keep.sum())
    n_score = 0
    if max_abs_score < 10000:
        big = np.abs(score.astype(np.int32)) > max_abs_score
        n_score = int((big & keep).sum())
        keep &= ~big
    if not keep.all():
        flat = flat[np.repeat(keep, n)]
        score, result, n, hce = score[keep], result[keep], n[keep], hce[keep]
    start = np.zeros(len(n), dtype=np.int64)
    np.cumsum(n[:-1].astype(np.int64), out=start[1:])
    stats = dict(files=list(paths), version=versions.pop(), raw_records=int(raw), duplicates=int(n_dup),
                 dup_pct=100.0 * n_dup / max(raw, 1), score_filtered=int(n_score),
                 records=int(len(n)), features=int(len(flat)),
                 mean_features=float(len(flat) / max(len(n), 1)),
                 them_verified=bool(verify_them), load_sec=round(time.time() - t0, 1))
    log(f"[kjfeat] raw={raw} dup={n_dup} ({stats['dup_pct']:.2f}%) score_filtered={n_score} "
        f"kept={len(n)} mean_feat={stats['mean_features']:.1f} in {stats['load_sec']}s")
    return Dataset(score, result, n, start, flat, stats, hce, stats['version'])


def write_records(path: str, records, append: bool = False):
    """records: iterable of (score, result, us_list, them_list)."""
    with open(path, "ab" if append else "wb") as f:
        if not append:
            f.write(FEAT_MAGIC)
        for score, result, us, them in records:
            assert len(us) == len(them) and len(us) < 256
            s = max(-10000, min(10000, int(score)))
            f.write(np.array([s], "<i2").tobytes())
            f.write(np.array([result, ], "i1").tobytes())
            f.write(bytes([len(us)]))
            f.write(np.asarray(us, "<u2").tobytes())
            f.write(np.asarray(them, "<u2").tobytes())
