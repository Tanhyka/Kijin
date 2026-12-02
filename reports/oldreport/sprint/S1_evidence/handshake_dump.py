"""Dump the full clp 1 handshake (all lines incl. options) of an engine.
Usage: py -3.12 -I handshake_dump.py <engine.exe>"""
import subprocess, sys, pathlib, threading

path = str(pathlib.Path(sys.argv[1]).resolve())
p = subprocess.Popen([path], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                     text=True, bufsize=1, cwd=str(pathlib.Path(path).parent))
t = threading.Timer(10, p.kill); t.start()
p.stdin.write("clp 1\n"); p.stdin.flush()
for line in p.stdout:
    print(line.rstrip())
    if line.strip() == "clpok":
        break
p.stdin.write("isready\n"); p.stdin.flush()
for line in p.stdout:
    print(line.rstrip())
    if line.strip() == "readyok":
        break
p.stdin.write("quit\n"); p.stdin.flush()
p.wait(5); t.cancel()
print("exit", p.returncode)
