"""Evaluator B6: same cases/limits as S1_agreed B6, but records every measurement (no stop at the first failure).
Usage: B6_measure.py <exe abs> <positions file>"""
import importlib.util, pathlib, sys, time
root = pathlib.Path(__file__).resolve().parents[3]
spec = importlib.util.spec_from_file_location("rc", str(root / "tools" / "run_checks.py"))
rc = importlib.util.module_from_spec(spec); spec.loader.exec_module(rc)
exe = sys.argv[1]
pos = [rc.START_LPPN] + [l.strip() for l in open(sys.argv[2], encoding="utf8") if l.startswith("lppn1")]
viol, worst, n = [], {}, 0
def rec(name, ok, msg, ms=None):
    global n
    n += 1
    if ms is not None:
        worst[name] = max(worst.get(name, 0), ms)
    if not ok:
        viol.append(msg); print("VIOL", msg, flush=True)
for threads in (1, 4):
    e = rc.Proto(exe); e.option("Threads", threads); e.option("Hash", 256); rid = 0
    for pi, lp in enumerate(pos):
        st = rc.export_game(rc.game_of(lp))
        cases = [("movetime150", "movetime 150", 180), ("movetime1000", "movetime 1000", 1030),
                 ("clock6+0.4b", "camtime 6000 xanhtime 6000 camperiod 400 xanhperiod 400", 500 if pi == 0 else 1900),
                 ("byo0.4", "camtime 0 xanhtime 0 camperiod 400 xanhperiod 400", 430),
                 ("inc6+0.1", "camtime 6000 xanhtime 6000 caminc 100 xanhinc 100", 1630)]
        for r in range(3):
            for name, args, limit in cases:
                rid += 1; e.position(st)
                t0 = time.perf_counter(); e.send(f"go id {rid} {args}")
                lines = e.wait(lambda l: l.startswith(f"bestmove id {rid} "), 30)
                ms = (time.perf_counter() - t0) * 1000
                time.sleep(0.05); extra = []
                while not e.q.empty():
                    extra.append(e.q.get())
                one = sum(l.startswith(f"bestmove id {rid} ") for l in lines + [x for x in extra if x]) == 1
                mv = rc.bestmove(lines, rid)
                legal = mv is not None and rc.legal_on(lp, mv)
                print(f"T{threads} pos{pi} r{r} {name}: {ms:.0f} ms (limit {limit:.0f}) legal={legal} one={one}", flush=True)
                rec(name, ms <= limit and legal and one, f"{name} T{threads} pos{pi} r{r}: {ms:.0f} ms limit {limit:.0f} legal={legal} one={one}", ms)
            rid += 1; e.position(st); e.send(f"go id {rid} infinite"); time.sleep(0.2)
            t0 = time.perf_counter(); e.send("stop")
            lines = e.wait(lambda l: l.startswith(f"bestmove id {rid} "), 5)
            ms = (time.perf_counter() - t0) * 1000; mv = rc.bestmove(lines, rid)
            legal = mv is not None and rc.legal_on(lp, mv)
            print(f"T{threads} pos{pi} r{r} stop: {ms:.0f} ms legal={legal}", flush=True)
            rec("stop", ms <= 100 and legal, f"stop T{threads} pos{pi} r{r}: {ms:.0f} ms legal={legal}", ms)
        rid += 1; e.position(st); lines = e.wait(lambda l: False or l.startswith(f"bestmove id {rid} "), 60) if not e.send(f"go id {rid} depth 6") else None
        depths = [rc.dec(l.split()[4])["depth"] for l in lines if l.startswith(f"info id {rid} info64 ")]
        mv = rc.bestmove(lines, rid); legal = mv is not None and rc.legal_on(lp, mv)
        print(f"T{threads} pos{pi} depth6: max depth {max(depths) if depths else None} legal={legal}", flush=True)
        rec("depth6", 6 in depths and legal, f"depth6 T{threads} pos{pi}: {depths[-3:]} legal={legal}")
        rid += 1; e.position(st); e.send(f"go id {rid} nodes 100000")
        lines = e.wait(lambda l: l.startswith(f"bestmove id {rid} "), 60)
        nodes = [rc.dec(l.split()[4])["nodes"] for l in lines if l.startswith(f"info id {rid} info64 ")]
        cap = 110000 if threads == 1 else 120000
        mv = rc.bestmove(lines, rid); legal = mv is not None and rc.legal_on(lp, mv)
        print(f"T{threads} pos{pi} nodes100000: last {nodes[-1:]} cap {cap} legal={legal}", flush=True)
        rec("nodes", bool(nodes) and nodes[-1] <= cap and legal, f"nodes T{threads} pos{pi}: {nodes[-1:]} legal={legal}")
    code, secs = e.close()
# B8(d) with legality: Threads 1 -> 4 -> 2 -> 4 between searches
e = rc.Proto(exe); rid = 9000
for t in (1, 4, 2, 4):
    e.option("Threads", t); rid += 1; e.position(rc.export_game(rc.Game()))
    e.send(f"go id {rid} movetime 100"); lines = e.wait(lambda l: l.startswith(f"bestmove id {rid} "), 10)
    mv = rc.bestmove(lines, rid); legal = mv is not None and rc.legal_on(rc.START_LPPN, mv)
    print(f"B8d Threads {t}: legal={legal}", flush=True); rec("b8d", legal, f"B8d Threads {t} legal={legal}")
e.close()
print(f"\nchecks={n} violations={len(viol)}")
print("worst:", " ".join(f"{k}={v:.0f}ms" for k, v in worst.items()))
for v in viol: print("  ", v)
