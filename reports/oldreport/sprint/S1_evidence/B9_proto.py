"""Evaluator B9 protocol part: Threads=4, go movetime 1000, go infinite + stop, quit (ASan/UBSan build).
Usage: B9_proto.py <asan exe abs>"""
import importlib.util, os, pathlib, subprocess, sys, time
root = pathlib.Path(__file__).resolve().parents[3]
spec = importlib.util.spec_from_file_location("rc", str(root / "tools" / "run_checks.py"))
rc = importlib.util.module_from_spec(spec); spec.loader.exec_module(rc)
os.environ["PATH"] = r"C:\Program Files\LLVM\lib\clang\23\lib\windows;" + os.environ["PATH"]
p = subprocess.Popen([sys.argv[1]], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, bufsize=1)
e = rc.Proto.__new__(rc.Proto)
e.p = p
import queue, threading
e.q = queue.Queue()
threading.Thread(target=e._read, daemon=True).start()
err = []
threading.Thread(target=lambda: err.extend(p.stderr.readlines()), daemon=True).start()
steps = []
try:
    e.send("clp 1"); e.wait(lambda l: l == "clpok", 20); steps.append("clpok")
    e.option("Threads", 4); e.option("Hash", 256); steps.append("options")
    e.position(rc.export_game(rc.Game()))
    e.send("go id 1 movetime 1000"); e.wait(lambda l: l.startswith("bestmove id 1 "), 20); steps.append("movetime 1000 bestmove")
    e.position(rc.export_game(rc.Game()))
    e.send("go id 2 infinite"); time.sleep(0.5); e.send("stop"); e.wait(lambda l: l.startswith("bestmove id 2 "), 20); steps.append("infinite/stop bestmove")
except Exception as ex:
    steps.append(f"FAILED: {ex}")
code, secs = e.close(5)
time.sleep(0.5)
print("steps:", steps)
print(f"exit code {code} after quit ({secs:.1f}s)")
print("stderr:", "".join(err)[:2000])
