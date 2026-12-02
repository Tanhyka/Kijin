"""Compute window guard for heavy Kijin jobs (user rule, 2026-11-28).

Heavy work (self-play, GPU training, long matches) may run only Monday-Friday:
  * HARD window 00:01 -> 18:00: new jobs may start, jobs run freely.
  * SOFT window 18:00 -> 20:00: no new job may start; a running job may finish
    its current unit (game / epoch / shard) and must stop by 20:00.
  * Saturday, Sunday and 20:00 -> 00:01: nothing heavy.
Max resources inside the window: 10 of 12 threads + GPU.

CLI:
  py -3.12 tools/window.py status      # prints OPEN / SOFT / CLOSED, exit 0 / 1 / 2
  py -3.12 tools/window.py wait        # blocks until the hard window is open
Python:
  from window import can_start, must_stop, seconds_left
"""
import datetime as dt
import sys
import time

MAX_THREADS = 10
START = dt.time(0, 1)
HARD_END = dt.time(18, 0)
SOFT_END = dt.time(20, 0)


def state(now=None):
    now = now or dt.datetime.now()
    if now.weekday() >= 5:          # Saturday=5, Sunday=6
        return "CLOSED"
    t = now.time()
    if START <= t < HARD_END:
        return "OPEN"
    if HARD_END <= t < SOFT_END:
        return "SOFT"
    return "CLOSED"


def can_start(now=None):
    """True if a new heavy unit of work may be started."""
    return state(now) == "OPEN"


def must_stop(now=None):
    """True if a running heavy job must stop immediately."""
    return state(now) == "CLOSED"


def seconds_left(now=None, soft=False):
    """Seconds until the hard (or soft) end of today's window; 0 if closed."""
    now = now or dt.datetime.now()
    s = state(now)
    if s == "CLOSED" or (s == "SOFT" and not soft):
        return 0
    end = dt.datetime.combine(now.date(), SOFT_END if soft else HARD_END)
    return max(0, int((end - now).total_seconds()))


def next_open(now=None):
    now = now or dt.datetime.now()
    if can_start(now):
        return now
    day = now.date()
    for _ in range(8):
        cand = dt.datetime.combine(day, START)
        if cand > now and cand.weekday() < 5:
            return cand
        day += dt.timedelta(days=1)
    raise RuntimeError("no window found")


def main(argv):
    cmd = argv[1] if len(argv) > 1 else "status"
    if cmd == "status":
        s = state()
        print(s, f"hard_left={seconds_left()}s soft_left={seconds_left(soft=True)}s",
              f"next_open={next_open():%Y-%m-%d %H:%M}", f"max_threads={MAX_THREADS}")
        return {"OPEN": 0, "SOFT": 1, "CLOSED": 2}[s]
    if cmd == "wait":
        while not can_start():
            time.sleep(min(600, max(5, (next_open() - dt.datetime.now()).total_seconds())))
        print("OPEN")
        return 0
    print(__doc__)
    return 3


if __name__ == "__main__":
    sys.exit(main(sys.argv))
