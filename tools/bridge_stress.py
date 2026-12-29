"""Loads the bridge for hours and tells whether it restarted, froze or lost memory.

    python tools/bridge_stress.py --until 06:30 --out <folder>      (or --minutes 5)

GET requests only: nothing here runs the pump, heats, tares, updates or sends a line to the R4, except the reading of the journal
(`j`), JOURNAL_EVERY_S apart at most. The bridge writes its copy of the journal in the flash only when it changed.

The load runs by blocks of LOAD_S, then stops for CALM_S: the free memory of the calm periods, compared with each other, shows a leak.
It also stops while the scale is connected or an update runs (somebody uses the machine), and PAUSE_AFTER_USE_S after.

--fake-scale COM<n>: a false Timemore Dot (tools/fake_dot, on a spare ESP32-S3) comes and goes meanwhile, all the time, the calm periods
included. Its weights go to the R4 as those of the real scale: better with the machine off. It disappears 90 s after the end of this
script. It needs pyserial (the Python of PlatformIO has it). The real scale is still seen, and still pauses the load.

In the folder: samples.csv (one line a minute), events.txt, restart_<n>_log.txt (the /log after each restart), report.txt (written at
the end: its presence means that the run is over). A file named `stop` in the folder ends the run.
"""
import argparse
import collections
import datetime
import http.client
import json
import os
import random
import re
import socket
import threading
import time

LOAD_S = 50 * 60
CALM_S = 10 * 60
SETTLE_S = 5 * 60            # of a calm period, before its memory counts
PAUSE_AFTER_USE_S = 15 * 60
SAMPLE_S = 60
JOURNAL_EVERY_S = 60
TIMEOUT_S = 30
MAX_CRASHES = 5              # enough to study: the run ends
PLANNED = "software restart"

lock = threading.Lock()
counts = collections.Counter()
latencies = collections.defaultdict(list)     # since the last sample
worst = collections.defaultdict(float)
errors = collections.Counter()
load = threading.Event()
over = threading.Event()
last_journal = 0.0


class Bridge:
    def __init__(self, name):
        self.name = name
        self.ip = None

    def address(self):
        ip = self.ip
        if ip is None:
            ip = self.ip = socket.gethostbyname(self.name)
        return ip

    def get(self, path, host=None, timeout=TIMEOUT_S):
        connection = http.client.HTTPConnection(self.address(), 80, timeout=timeout)
        try:
            connection.request("GET", path, headers={"Host": host or self.name, "Connection": "close"})
            answer = connection.getresponse()
            return answer.status, answer.read().decode("utf-8", "replace")
        finally:
            connection.close()

    def open_raw(self, path):
        client = socket.create_connection((self.address(), 80), timeout=TIMEOUT_S)
        client.sendall(f"GET {path} HTTP/1.1\r\nHost: {self.name}\r\nConnection: close\r\n\r\n".encode())
        return client


# ---- what the workers do

def leaves_early(bridge):
    with bridge.open_raw("/app.apk") as client:
        client.recv(2048)


def reads_slowly(bridge):
    with bridge.open_raw("/") as client:
        for _ in range(8):
            if not client.recv(512):
                break
            time.sleep(0.5)


def says_nothing(bridge):
    with socket.create_connection((bridge.address(), 80), timeout=TIMEOUT_S):
        time.sleep(3)


def half_request(bridge):
    with socket.create_connection((bridge.address(), 80), timeout=TIMEOUT_S) as client:
        client.sendall(b"GET /state HTTP/1.1\r\nHo")
        time.sleep(1)


def wrong_host(bridge):
    status, _ = bridge.get("/state", host="example.invalid")
    if status == 200:
        raise RuntimeError("answered to a foreign Host")


def unknown_path(bridge):
    status, _ = bridge.get("/nothing-here")
    if status != 404:
        raise RuntimeError(f"status {status}")


def page(path):
    def action(bridge):
        status, _ = bridge.get(path)
        if status != 200:
            raise RuntimeError(f"status {status}")
    return action


def one_curve(bridge):
    status, text = bridge.get("/fast")
    numbers = [line.split()[0] for line in text.splitlines() if line.strip()]
    if status != 200:
        raise RuntimeError(f"status {status}")
    if numbers:
        page("/fast?n=" + random.choice(numbers))(bridge)


ACTIONS = [   # weight, name, action
    (30, "state", page("/state")),
    (25, "console", page("/console?since=0")),
    (8, "page", page("/")),
    (8, "status", page("/status")),
    (6, "log", page("/log")),
    (5, "memory", page("/memory")),
    (6, "fast", one_curve),
    (3, "apk", page("/app.apk")),
    (2, "leaves_early", leaves_early),
    (2, "reads_slowly", reads_slowly),
    (2, "says_nothing", says_nothing),
    (2, "half_request", half_request),
    (1, "wrong_host", wrong_host),
    (1, "unknown_path", unknown_path),
]


def choose():
    global last_journal
    with lock:
        if time.monotonic() - last_journal >= JOURNAL_EVERY_S:
            last_journal = time.monotonic()
            return "journal", page("/journal")
    _, name, action = random.choices(ACTIONS, weights=[a[0] for a in ACTIONS])[0]
    return name, action


def worker(bridge):
    while not over.is_set():
        if not load.wait(1):
            continue
        name, action = choose()
        start = time.monotonic()
        try:
            action(bridge)
            error = None
        except Exception as e:   # any failure is a result here, never the end of the run
            error = f"{name}: {type(e).__name__} {str(e)[:60]}"
        took = time.monotonic() - start
        with lock:
            counts[name] += 1
            if error:
                errors[error] += 1
            else:
                latencies[name].append(took)
                worst[name] = max(worst[name], took)
        if error:
            over.wait(1)


# ---- the false scale

class FakeScale(threading.Thread):
    """Keeps the false scale there (`k` every 20 s) and reads what it says."""

    def __init__(self, port, file):
        super().__init__(daemon=True)
        self.port, self.file = port, file
        self.linked = False
        self.linked_until = 0.0       # the bridge notices the end of a link some seconds after
        self.heard = 0.0
        self.counts = collections.Counter()

    def run(self):
        import serial
        while not over.is_set():
            try:
                line = serial.Serial()
                line.port, line.baudrate, line.timeout, line.write_timeout = self.port, 115200, 1, 2
                line.dtr = line.rts = False
                line.open()
                with line:
                    asked = 0.0
                    while not over.is_set():
                        if time.monotonic() - asked >= 20:
                            line.write(b"k")
                            asked = time.monotonic()
                        self.take(line.readline().decode("ascii", "replace").strip())
            except Exception as e:    # the port goes at each restart of the false scale
                self.take(f"PORT {type(e).__name__}")
                self.set_linked(False)
                over.wait(2)

    def set_linked(self, linked):
        if self.linked and not linked:
            self.linked_until = time.monotonic()
        self.linked = linked

    def take(self, text):
        if not text or "after 0 s, 0 samples" in text:   # its own disconnection, seen as a new link for an instant
            return
        self.heard = time.monotonic()
        word = text.split()[0]
        if word == "STATUS":
            self.set_linked(" linked" in text)
            return
        if word in ("LINKED", "ENDED"):
            self.set_linked(word == "LINKED")
        what = "ended: " + text.split(": ", 1)[1] if word == "ENDED" and ": " in text else word
        self.counts[what] += 1
        with open(self.file, "a", encoding="utf-8") as f:
            f.write(f"{datetime.datetime.now():%H:%M:%S}  {text}\n")

    def explains_link(self):
        return self.linked or time.monotonic() - self.linked_until < 60


# ---- what is watched

def read_health(bridge):
    state = json.loads(bridge.get("/state")[1])
    memory = bridge.get("/memory")[1]
    m = re.match(r"Uptime (\d+) s, free now (\d+) B, lowest since the start (\d+) B", memory)
    if not m:
        raise RuntimeError("unreadable /memory")
    rows = [line.split() for line in memory.splitlines()[2:] if line.strip()]
    largest = int(rows[-1][2]) if rows else 0
    return state, int(m[1]), int(m[2]), int(m[3]), largest


def starts(log):
    return [line for line in log.splitlines() if re.match(r"start \d+ ", line)]


def percentile(values, share):
    values = sorted(values)
    return values[min(len(values) - 1, int(len(values) * share))] if values else 0.0


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--host", default="coffee-screen.local")
    parser.add_argument("--out", required=True)
    parser.add_argument("--workers", type=int, default=4)
    parser.add_argument("--fake-scale", metavar="COM<n>")
    end_option = parser.add_mutually_exclusive_group(required=True)
    end_option.add_argument("--minutes", type=float)
    end_option.add_argument("--until", help="HH:MM, the next one")
    args = parser.parse_args()

    now = datetime.datetime.now()
    if args.until:
        end = now.replace(hour=int(args.until[:2]), minute=int(args.until[3:]), second=0)
        if end <= now:
            end += datetime.timedelta(days=1)
    else:
        end = now + datetime.timedelta(minutes=args.minutes)

    os.makedirs(args.out, exist_ok=True)
    path = lambda name: os.path.join(args.out, name)
    if os.path.exists(path("report.txt")) or os.path.exists(path("stop")):
        parser.error("this folder holds a finished run, or a file `stop`: give another one")

    def event(text):
        line = f"{datetime.datetime.now():%Y-%m-%d %H:%M:%S}  {text}"
        with open(path("events.txt"), "a", encoding="utf-8") as f:
            f.write(line + "\n")
        print(line, flush=True)

    bridge = Bridge(args.host)
    state, uptime, free, lowest, largest = read_health(bridge)   # the bridge must answer at the start
    known = starts(bridge.get("/log")[1])
    first_state = state
    event(f"start, until {end:%Y-%m-%d %H:%M}, {args.workers} workers, bridge {state['bridgeVersion']}, uptime {uptime} s, "
          f"free {free} B, lowest {lowest} B, rssi {state['rssi']}")

    with open(path("samples.csv"), "w", encoding="utf-8") as f:
        f.write("time,phase,uptime_s,free_B,lowest_B,largest_B,rssi,r4,scale,requests,errors,median_ms,p95_ms,max_ms\n")

    for _ in range(args.workers):
        threading.Thread(target=worker, args=(bridge,), daemon=True).start()

    fake = FakeScale(args.fake_scale, path("fake_scale.txt")) if args.fake_scale else None
    if fake:
        import serial   # noqa: F401  (missing: said now, not in a thread)
        fake.start()
        event("false scale on " + args.fake_scale)

    began = time.monotonic()
    last_seen = time.monotonic()      # last health read that worked
    last_uptime = uptime
    pause_until = 0.0
    silent_since = None
    longest_silence = 0.0
    calm = []                         # (time, free, largest) at the end of each calm period
    calm_taken = -1
    crashes = []
    planned = []
    silences = 0
    restarts_unread = False
    reason = "end time"

    while datetime.datetime.now() < end:
        if os.path.exists(path("stop")):
            reason = "file `stop`"
            break
        elapsed = time.monotonic() - began
        cycle, inside = divmod(elapsed, LOAD_S + CALM_S)
        paused = time.monotonic() < pause_until
        phase = "silent" if silent_since else "pause" if paused else "load" if inside < LOAD_S else "calm"
        (load.set if phase == "load" else load.clear)()

        over.wait(min(SAMPLE_S, 15 if silent_since else SAMPLE_S))
        try:
            state, uptime, free, lowest, largest = read_health(bridge)
        except Exception as e:
            bridge.ip = None          # the address may have changed
            if silent_since is None and time.monotonic() - last_seen > 2 * SAMPLE_S:
                silent_since = last_seen
                silences += 1
                event(f"the bridge no longer answers ({type(e).__name__} {str(e)[:60]}): the load stops until it does")
            continue
        gap = time.monotonic() - last_seen
        longest_silence = max(longest_silence, gap)
        if silent_since is not None:
            event(f"the bridge answers again after {time.monotonic() - silent_since:.0f} s")
            silent_since = None
        last_seen = time.monotonic()

        if uptime < last_uptime:
            restarts_unread = True
        last_uptime = uptime
        if restarts_unread:
            try:
                log = bridge.get("/log")[1]
                new = [line for line in starts(log) if line not in known]
                with open(path(f"restart_{len(crashes) + len(planned) + 1}_log.txt"), "w", encoding="utf-8") as f:
                    f.write(log)
                known += new
                for line in new or ["restart without a line in /log"]:
                    (planned if PLANNED in line else crashes).append(line)
                    event("RESTART: " + line)
                restarts_unread = False
            except Exception as e:
                event(f"restart seen, /log not read yet ({type(e).__name__})")

        real_scale = state["scale"] in ("connecting", "connected") and not (fake and fake.explains_link())
        if real_scale or state["updating"]:
            if not paused:
                event(f"in use (scale {state['scale']}, updating {state['updating']}): the load is paused")
            pause_until = time.monotonic() + PAUSE_AFTER_USE_S
        if phase == "calm" and inside >= LOAD_S + SETTLE_S and calm_taken != cycle:
            calm_taken = cycle
            calm.append((datetime.datetime.now(), free, largest))
            event(f"calm: free {free} B, largest block {largest} B, lowest {lowest} B")

        with lock:
            window = [v for values in latencies.values() for v in values]
            latencies.clear()
            total, failed = sum(counts.values()), sum(errors.values())
        with open(path("samples.csv"), "a", encoding="utf-8") as f:
            f.write(f"{datetime.datetime.now():%Y-%m-%d %H:%M:%S},{phase},{uptime},{free},{lowest},{largest},{state['rssi']},"
                    f"{int(state['r4'])},{state['scale']},{total},{failed},{percentile(window, 0.5) * 1000:.0f},"
                    f"{percentile(window, 0.95) * 1000:.0f},{max(window, default=0) * 1000:.0f}\n")
        if len(crashes) >= MAX_CRASHES:
            reason = f"{MAX_CRASHES} crashes"
            break

    load.clear()
    over.set()
    time.sleep(3)
    if fake:
        event(f"false scale: {dict(fake.counts)}, weights sent to the R4 {state['weightsSent'] - first_state['weightsSent']}, "
              f"failed {state['weightsFailed'] - first_state['weightsFailed']} (since the start, or the last restart of the bridge)")
    with lock:
        lines = [
            f"End: {reason}, after {(time.monotonic() - began) / 3600:.2f} h",
            f"Bridge {first_state['bridgeVersion']}, R4 {first_state['r4Version']}",
            f"Crashes (panic, watchdog, brownout, power, frozen loop): {len(crashes)}", *["  " + c for c in crashes],
            f"Planned restarts (update): {len(planned)}", *["  " + p for p in planned],
            f"Restart seen, cause not read: {'yes' if restarts_unread else 'no'}",
            f"Silences: {silences}, longest time between two health reads {longest_silence:.0f} s"
            + (" - STILL SILENT AT THE END" if silent_since else ""),
            f"Last health: uptime {last_uptime} s, free {free} B, lowest {lowest} B, largest block {largest} B",
            "Free memory in the calm periods (a steady fall = a leak):",
            *[f"  {t:%H:%M}  free {f} B, largest {b} B" for t, f, b in calm],
            f"Requests: {sum(counts.values())}, errors: {sum(errors.values())}",
            *[f"  {name}: {n}, worst {worst[name]:.1f} s" for name, n in counts.most_common()],
            *(["False scale:", *[f"  {n} x {what}" for what, n in fake.counts.most_common()]] if fake else []),
            "Errors:", *[f"  {n} x {e}" for e, n in errors.most_common(20)],
        ]
    with open(path("report.tmp"), "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")
    os.replace(path("report.tmp"), path("report.txt"))
    event("end: " + reason)


if __name__ == "__main__":
    main()
