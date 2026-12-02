"""Reader / writer for the clpbin1 training record format (layout: Kijinengine/engine/src/binfmt.h).

    py -3.12 -I tools/clpbin.py unpack file.bin          -> "lppn|score|result|ply|best_move_raw" lines on stdout
    py -3.12 -I tools/clpbin.py count file.bin
"""
import struct, sys

MAGIC = b"CLPBIN1\n"
PCHAR = "VTSKXLPB"  # piece type chars, index = type (VUONG..BINH)
HEAD = 24 + 11


def _piece_tok(byte):
    ch = PCHAR[byte & 7]
    if (byte >> 3) & 1:
        ch = ch.lower()
    return f"{ch}{(byte >> 4) & 3}"


def records(data):
    """Yields dict(score, result, ply, move, lppn) for every record of a clpbin1 byte string."""
    if data[:8] != MAGIC:
        raise ValueError("not a clpbin1 file")
    i, n = 8, len(data)
    while i < n:
        if n - i < HEAD:
            raise ValueError("truncated record")
        score, result, ply, move, flags = struct.unpack_from("<hbHIB", data, i)
        pris = data[i + 10:i + 24]
        occ = int.from_bytes(data[i + 24:i + 35], "little")
        i += HEAD
        rows = [""] * 9
        last = [-1] * 9
        for s in range(81):
            if not (occ >> s) & 1:
                continue
            toks = []
            while True:
                b = data[i]
                i += 1
                toks.append(_piece_tok(b))
                if not b & 0x80:
                    break
            r, c = divmod(s, 9)
            gap = c - (last[r] + 1)
            rows[r] += (str(gap) if gap else "") + (toks[0] if len(toks) == 1 else "[" + "".join(toks) + "]")
            last[r] = c
        board = "/".join(rows[r] + (str(8 - last[r]) if last[r] < 8 else "") for r in range(9))
        res = lambda l, p: ("L" if l else "") + ("P" if p else "") or "-"
        hands = []
        for col in range(2):
            h = "".join(PCHAR[t] * pris[col * 7 + t - 1] for t in range(1, 8))
            hands.append(h or "-")
        lppn = (f"lppn1 {board} {'x' if flags & 1 else 'c'} {res(flags & 2, flags & 4)}/{res(flags & 8, flags & 16)} "
                f"{hands[0]}/{hands[1]} {ply}")
        yield dict(score=score, result=result, ply=ply, move=move, lppn=lppn)


if __name__ == "__main__":
    cmd, path = sys.argv[1], sys.argv[2]
    data = open(path, "rb").read()
    if cmd == "unpack":
        for r in records(data):
            print(f"{r['lppn']}|{r['score']}|{r['result']}|{r['ply']}|{r['move']}")
    elif cmd == "count":
        print(sum(1 for _ in records(data)))
