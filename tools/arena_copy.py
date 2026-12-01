"""Copies the LPGF records + summary.json of Kijin-vs-Homei matches to the Arena folder (user permission 2026-12-01).
Usage: py -3.12 -I tools/arena_copy.py <games subfolder name> [...]     (names under Kijin\games)
       py -3.12 -I tools/arena_copy.py --all-homei                      (every folder whose summary has a Homei opponent)"""
import json, pathlib, shutil, sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
DEST = pathlib.Path(r"E:\all-code\Code1\CLP_dataset\selfplay\Arena\Kijin vs Homei")


def copy(name):
    src = ROOT / "games" / name
    if not (src / "summary.json").exists():
        print("skip (no summary):", name)
        return
    dst = DEST / name
    dst.mkdir(parents=True, exist_ok=True)
    n = 0
    for f in list(src.glob("*.lpgf")) + [src / "summary.json"]:
        shutil.copy2(f, dst / f.name)
        n += f.suffix == ".lpgf"
    print(f"{name}: {n} lpgf -> {dst}")


if __name__ == "__main__":
    if sys.argv[1:] == ["--all-homei"]:
        for d in sorted((ROOT / "games").iterdir()):
            s = d / "summary.json"
            if s.exists() and "Homei" in json.loads(s.read_text(encoding="utf8")).get("b", ""):
                copy(d.name)
    else:
        for n in sys.argv[1:]:
            copy(n)
