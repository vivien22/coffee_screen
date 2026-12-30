"""Asks the bridge what the phone app asks, at its pace, and tells what its user would have seen.

    python tools/app_sim.py <folder of a bridge_stress.py run>

As MainActivity / BridgeLink of app/: the state every 500 ms after the last answer (2 s at most), taken as gone after 6 failures in a row;
the temperature (`h`) every 2 s, the settings and the journal at the opening, one command at a time (20 s at most). It only reads. The
app is opened for some minutes, closed, opened again, until the run of the folder ends (its report.txt, or its file `stop`).
Writes app_events.txt and, at each closing, app_report.txt, with the calm periods of the run (the app alone) apart from its load.
"""
import collections
import datetime
import http.client
import os
import random
import socket
import sys
import threading
import time

NAME = "coffee-screen.local"
POLL_S, HEAT_S, CHECK_S, COMMAND_S, FAILURES_MAX = 0.5, 2, 2, 20, 6
FROZEN_S = 5      # a weight that old is seen as frozen

CALM_SURE_S = 8 * 60   # of the 10 min of a calm phase, seen from its first line: after, the load may have started again

folder = sys.argv[1]
path = lambda name: os.path.join(folder, name)
address = socket.gethostbyname(NAME)
stats = collections.defaultdict(collections.Counter)     # by phase
waits = collections.defaultdict(list)
longest = collections.defaultdict(float)
last_phase, phase_since = None, 0.0


def over():
    return os.path.exists(path("report.txt")) or os.path.exists(path("stop"))


def phase():
    try:
        with open(path("samples.csv"), encoding="utf-8") as f:
            now = collections.deque(f, 1)[0].split(",")[1]
    except (OSError, IndexError):
        return "load"
    # A line is written at the end of its minute: around a change, the phase is only known a minute later
    global last_phase, phase_since
    if now != last_phase:
        last_phase, phase_since = now, time.monotonic()
    return now if now != "calm" or time.monotonic() - phase_since < CALM_SURE_S else "calm or load"


def event(text):
    with open(path("app_events.txt"), "a", encoding="utf-8") as f:
        f.write(f"{datetime.datetime.now():%Y-%m-%d %H:%M:%S}  {text}\n")


def request(method, what, timeout):
    connection = http.client.HTTPConnection(address, 80, timeout=timeout)
    try:
        headers = {"Host": NAME, "Connection": "close"}
        if method == "POST":
            headers.update({"X-Coffee": "1", "Content-Length": "0"})
        connection.request(method, what, headers=headers)
        answer = connection.getresponse()
        text = answer.read()
        if answer.status >= 400:
            raise OSError(f"status {answer.status}")
        return text
    finally:
        connection.close()


def commands(closed):
    asked = ["s", "j"]
    while not closed.is_set():
        line = asked.pop(0) if asked else "h"
        now = phase()
        start = time.monotonic()
        try:
            text = request("POST", "/command?c=" + line, COMMAND_S)
            good = {"h": b"HEAT", "s": b"END", "j": b"END"}[line] in text
            stats[now][f"{line} {'answered' if good else 'CUT'}"] += 1
        except Exception as e:
            stats[now][f"{line} FAILED"] += 1
            event(f"{line} failed after {time.monotonic() - start:.1f} s ({type(e).__name__} {str(e)[:50]}), phase {now}")
        if not asked:
            closed.wait(HEAT_S)


def session(seconds):
    closed = threading.Event()
    worker = threading.Thread(target=commands, args=(closed,), daemon=True)
    worker.start()
    end = time.monotonic() + seconds
    seen = time.monotonic()
    failures = 0
    while time.monotonic() < end and not over():
        now = phase()
        start = time.monotonic()
        try:
            request("GET", "/state", CHECK_S)
            failures = 0
            stats[now]["state answered"] += 1
            waits[now].append(time.monotonic() - start)
            age = time.monotonic() - seen
            seen = time.monotonic()
            longest[now] = max(longest[now], age)
            if age >= FROZEN_S:
                stats[now][f"weight frozen {FROZEN_S} s or more"] += 1
                event(f"weight frozen {age:.1f} s, phase {now}")
        except Exception:
            failures += 1
            stats[now]["state failed"] += 1
            if failures >= FAILURES_MAX:
                stats[now]["DISCONNECTED (message of the app)"] += 1
                event(f"DISCONNECTED: no state for {time.monotonic() - seen:.1f} s, phase {now}")
                break
        time.sleep(POLL_S)
    closed.set()
    worker.join(COMMAND_S + 5)


def report(sessions):
    lines = [f"App sessions: {sessions}"]
    for name, counts in stats.items():
        w = sorted(waits[name]) or [0]
        lines += [f"Phase {name}: state median {w[len(w) // 2] * 1000:.0f} ms, p95 {w[int(len(w) * 0.95)] * 1000:.0f} ms, "
                  f"longest time without a state {longest[name]:.1f} s", *[f"  {n} x {k}" for k, n in counts.most_common()]]
    with open(path("app_report.txt"), "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")


sessions = 0
event("start")
while not over():
    sessions += 1
    session(random.choice([20, 60, 180, 600, 900]))
    report(sessions)
    time.sleep(random.choice([2, 10, 60]))
event("end")
