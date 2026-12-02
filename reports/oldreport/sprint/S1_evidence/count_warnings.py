"""Count unique compiler warnings (key = file:line:code) in a build log.
Usage: py -3.12 -I count_warnings.py <log> <out_keys.txt>"""
import re, sys, os

log, out = sys.argv[1], sys.argv[2]
text = open(log, encoding="utf-8", errors="replace").read()
keys = set()
# MSVC: path(line): warning C4996: ...   or path(line,col): warning C4100: ...
for m in re.finditer(r"^(.*?)\((\d+)(?:,\d+)?\)\s*:\s*warning\s+(C\d+)", text, re.M):
    keys.add((os.path.basename(m.group(1)), int(m.group(2)), m.group(3)))
# clang-cl: path(line,col): warning: msg [-Wxxx]
for m in re.finditer(r"^(.*?)\((\d+)(?:,\d+)?\)\s*:\s*warning:.*?\[(-W[\w\-+=#]+)", text, re.M):
    keys.add((os.path.basename(m.group(1)), int(m.group(2)), m.group(3)))
# clang plain style: path:line:col: warning: msg [-Wxxx]
for m in re.finditer(r"^(.*?):(\d+):\d+:\s*warning:.*?\[(-W[\w\-+=#]+)", text, re.M):
    keys.add((os.path.basename(m.group(1)), int(m.group(2)), m.group(3)))
raw = len(re.findall(r"warning", text))
with open(out, "w", encoding="utf-8") as f:
    for k in sorted(keys):
        f.write(f"{k[0]}:{k[1]}:{k[2]}\n")
print(f"unique={len(keys)} raw_lines_with_'warning'={raw}")
