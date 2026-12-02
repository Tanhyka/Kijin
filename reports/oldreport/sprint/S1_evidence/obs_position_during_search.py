"""Evaluator observation: 'go infinite', then 'position ...' (no stop), then 'stop' 0.5 s later.
Does the engine still answer bestmove / readyok? Usage: obs_position_during_search.py <exe abs>"""
import importlib.util, pathlib, sys, time
root = pathlib.Path(__file__).resolve().parents[3]
spec = importlib.util.spec_from_file_location("rc", str(root / "tools" / "run_checks.py"))
rc = importlib.util.module_from_spec(spec); spec.loader.exec_module(rc)
for cmd in ("position", "setoption name Hash value 16", "newgame"):
    e = rc.Proto(sys.argv[1])
    st = rc.export_game(rc.Game())
    e.position(st)
    e.send("go id 1 infinite"); time.sleep(0.2)
    e.send("position state64 " + rc.enc(st) if cmd == "position" else cmd)
    time.sleep(0.5); e.send("stop")
    try:
        e.wait(lambda l: l.startswith("bestmove id 1 "), 5)
        r = "bestmove within 5 s after stop"
    except rc.Fail as ex:
        r = f"NO bestmove 5 s after stop ({str(ex)[:40]})"
    code, secs = e.close(2)
    print(f"go infinite -> '{cmd.split()[0]}' -> stop: {r}; quit exit={code} after {secs:.1f}s", flush=True)
