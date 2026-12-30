"""Loads the bridge for hours and tells whether it restarted, froze or lost memory.

    python tools/bridge_stress.py --until 06:30 --out <folder>      (or --minutes 5)

Nothing here runs the pump, heats, updates nor changes a setting. The R4 is only asked for what it reads (R4_LINES), and for the journal
(`j`), JOURNAL_EVERY_S apart at most. The bridge writes its copy of the journal in the flash only when it changed.

The load runs by blocks of LOAD_S, then stops for CALM_S: the free memory of the calm periods, compared with each other, shows a leak.
It also stops while the scale is connected or an update runs (somebody uses the machine), and PAUSE_AFTER_USE_S after.

--fake-scale COM<n>: a false Timemore Dot (tools/fake_dot, on a spare ESP32-S3) comes and goes meanwhile, all the time, the calm periods
included, and is tared by POST /tare. Its weights go to the R4 as those of the real scale: better with the machine off. It disappears at the end of this
script (or 90 s after, if it is killed). It needs pyserial (the Python of PlatformIO has it). The real scale is still seen, and still pauses the load.

--wake: the R4 is left alone until its standby (its setting `standby`), then woken, again and again, half of the times with the weights
of the false scale, half without it, and once in three long enough for its screen to be off. This one sends lines to the R4: `h`, `s`, `p` (they read), and
`g push`, the short push of the encoder: in standby it only wakes, at rest it only asks for a tare. Nothing is pushed unless the R4 says
that its boiler is switched off (`s boiler 0`), as the waking would heat it. In r4.txt: what the R4 answered.

In the folder: samples.csv (one line a minute), events.txt, restart_<n>_log.txt (the /log after each restart), report.txt (written at
the end: its presence means that the run is over).
requests.csv has one line a request (start, action, ms to connect, to the first byte, in all, error) and pings.csv one line a ping: the
network stack answers a ping while the web server is busy, so a slow request is the Wi-Fi if the pings are lost at that time, the
queue of the server if its connection was slow or refused, a server held by another client if only its first byte was. A file named `stop` in the folder ends the run.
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
import subprocess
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

SLOW_S = 5.0                 # a request that is looked at in the report

lock = threading.Lock()
timing = threading.local()                    # of the request of this thread: start, connected, first (byte)
records = []                                  # (start, end, name, ms to connect, ms to the first byte, error), all of them
pings = []                                    # (time, ms or None)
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
            connection.connect()
            timing.connected = timing.connected or time.time()
            connection.request("GET", path, headers={"Host": host or self.name, "Connection": "close"})
            answer = connection.getresponse()
            timing.first = timing.first or time.time()
            return answer.status, answer.read().decode("utf-8", "replace")
        finally:
            connection.close()

    def connect(self):
        client = socket.create_connection((self.address(), 80), timeout=TIMEOUT_S)
        timing.connected = timing.connected or time.time()
        return client

    def open_raw(self, path):
        client = self.connect()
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
    with bridge.connect():
        time.sleep(3)


def half_request(bridge):
    with bridge.connect() as client:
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


skipped = set()              # --skip
false_scale = None           # the FakeScale of --fake-scale


def web_tare(bridge):
    """POST /tare, for the false scale only. 503: its link has just ended, or is not ready."""
    if not (false_scale and false_scale.linked):
        page("/state")(bridge)
        return
    connection = http.client.HTTPConnection(bridge.address(), 80, timeout=TIMEOUT_S)
    try:
        connection.request("POST", "/tare", headers={"Host": bridge.name, "X-Coffee": "1", "Connection": "close", "Content-Length": "0"})
        status = connection.getresponse().status
    finally:
        connection.close()
    with lock:
        false_scale.counts[f"web tare answered {status}"] += 1
    if status not in (303, 503):
        raise RuntimeError(f"status {status}")


R4_LINES = ["h", "b", "l", "v", "s"]     # they read only


def post(bridge, path):
    connection = http.client.HTTPConnection(bridge.address(), 80, timeout=TIMEOUT_S)
    try:
        connection.request("POST", path, headers={"Host": bridge.name, "X-Coffee": "1", "Connection": "close", "Content-Length": "0"})
        answer = connection.getresponse()
        return answer.status, answer.read().decode("utf-8", "replace")
    finally:
        connection.close()


def r4_line(bridge):
    line = random.choice(R4_LINES)
    status, text = post(bridge, "/command?c=" + line)
    if status != 200 or not text.strip():
        raise RuntimeError(f"{line}: status {status}")


def bad_line(bridge):
    status, _ = post(bridge, "/command?c=" + "x" * 60)     # too long: refused by the bridge, never sent
    if status != 400:
        raise RuntimeError(f"status {status}")


def raw_answer(client):
    data = client.recv(64)
    if not data.startswith(b"HTTP/1.1 200"):
        raise RuntimeError(f"answer {data[:30]!r}")
    while client.recv(4096):
        pass


def in_two_pieces(bridge):
    """A slow but honest client: it must be answered."""
    with bridge.connect() as client:
        client.sendall(b"GET /state HTTP/1.1\r\nHo")
        time.sleep(1)
        client.sendall(f"st: {bridge.name}\r\nConnection: close\r\n\r\n".encode())
        raw_answer(client)


def big_headers(bridge):
    with bridge.connect() as client:
        client.sendall(f"GET /state HTTP/1.1\r\nHost: {bridge.name}\r\nCookie: {'x' * 3000}\r\nConnection: close\r\n\r\n".encode())
        raw_answer(client)


def half_body(bridge):
    with bridge.connect() as client:
        client.sendall(f"POST /state HTTP/1.1\r\nHost: {bridge.name}\r\nContent-Length: 50\r\n\r\nshort".encode())
        time.sleep(1)


def silent_long(bridge):
    """As the connections a browser opens in advance."""
    with bridge.connect():
        time.sleep(8)


ACTIONS = [   # weight, name, action
    (30, "state", page("/state")),
    (25, "console", page("/console?since=0")),
    (8, "page", page("/")),
    (8, "status", page("/status")),
    (6, "log", page("/log")),
    (5, "memory", page("/memory")),
    (6, "fast", one_curve),
    (3, "apk", page("/app.apk")),
    (3, "tare", web_tare),
    (2, "leaves_early", leaves_early),
    (2, "reads_slowly", reads_slowly),
    (2, "says_nothing", says_nothing),
    (2, "half_request", half_request),
    (6, "r4_line", r4_line),
    (1, "bad_line", bad_line),
    (2, "in_two_pieces", in_two_pieces),
    (1, "big_headers", big_headers),
    (1, "half_body", half_body),
    (1, "silent_long", silent_long),
    (1, "wrong_host", wrong_host),
    (1, "unknown_path", unknown_path),
]


def choose():
    global last_journal
    with lock:
        if "journal" not in skipped and time.monotonic() - last_journal >= JOURNAL_EVERY_S:
            last_journal = time.monotonic()
            return "journal", page("/journal")
    _, name, action = random.choices(ACTIONS, weights=[0 if a[1] in skipped else a[0] for a in ACTIONS])[0]
    return name, action


def worker(bridge):
    while not over.is_set():
        if not load.wait(1):
            continue
        name, action = choose()
        start = time.monotonic()
        began = time.time()
        timing.connected = timing.first = None
        try:
            action(bridge)
            error = None
        except Exception as e:   # any failure is a result here, never the end of the run
            error = f"{name}: {type(e).__name__} {str(e)[:60]}"
        took = time.monotonic() - start
        connect_ms = round((timing.connected - began) * 1000) if timing.connected else None
        first_ms = round((timing.first - began) * 1000) if timing.first else None
        with lock:
            counts[name] += 1
            records.append((began, began + took, name, connect_ms, first_ms, error))
            if error:
                errors[error] += 1
            else:
                latencies[name].append(took)
                worst[name] = max(worst[name], took)
        if error:
            over.wait(1)


# ---- the network alone

def ping(bridge):
    while not over.is_set():
        sent = time.time()
        try:
            out = subprocess.run(["ping", "-n", "1", "-w", "2000", bridge.address()], capture_output=True, timeout=10,
                                 creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0)).stdout.decode("ascii", "replace")
            found = re.search(r"[=<](\d+) ?ms.*TTL=", out)      # in any language of Windows
        except Exception:
            found = None
        with lock:
            pings.append((sent, int(found[1]) if found else None))
        over.wait(1)


def explain_slow():
    """The report lines about the requests that failed or lasted more than SLOW_S."""
    lost = [t for t, ms in pings if ms is None]
    causes, during = collections.Counter(), collections.Counter()
    began = collections.defaultdict(list)
    for record in records:
        began[record[2]].append(record[0])
    slow = [r for r in records if r[5] or r[1] - r[0] >= SLOW_S]
    for start, end, name, connect_ms, first_ms, error in slow:
        near = [t for t in lost if start - 2 <= t <= end]
        kind = "no connection" if connect_ms is None else "slow connection" if connect_ms >= SLOW_S * 1000 / 2 else "slow answer"
        causes[kind + (", 2 pings lost or more" if len(near) > 1 else ", pings answered")] += 1
        # Who may have held the server: a request cut in its headers held it about 10 s until 7554537, a silent one 5 s until c460fca (2026-12-30)
        until = start + first_ms / 1000 if first_ms else end
        held = [k for k in ("half_request", "half_body", "silent_long", "says_nothing", "in_two_pieces", "reads_slowly", "leaves_early", "journal", "r4_line") if any(start - 11 <= t <= until for t in began[k])]
        during[held[0] if held else "NONE OF THEM"] += 1
    good = sorted(ms for _, ms in pings if ms is not None)
    return [f"Pings: {len(pings)}, lost {len(lost)}, median {percentile(good, 0.5)} ms, p99 {percentile(good, 0.99)} ms",
            f"Slow (over {SLOW_S:.0f} s) or failed requests: {len(slow)}", *[f"  {n} x {k}" for k, n in causes.most_common()],
            "  a request that holds the server ran just before or meanwhile: " + ", ".join(f"{k} {n}" for k, n in during.most_common(8))]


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
        self.samples = 0              # sent by the scale in the links that ended
        self.wanted = True            # False: the false scale goes, 90 s after the last `k`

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
                        if self.wanted and time.monotonic() - asked >= 20:
                            line.write(b"k")
                            asked = time.monotonic()
                        self.take(line.readline().decode("ascii", "replace").strip())
                    line.write(b"d")
            except Exception as e:    # the port goes at each restart of the false scale
                self.take(f"PORT {type(e).__name__}")
                self.set_linked(False)
                over.wait(2)

    def set_linked(self, linked):
        if self.linked and not linked:
            self.linked_until = time.monotonic()
        self.linked = linked

    def take(self, text):
        if not text or " after 0 s, " in text:   # its own disconnection, seen as a new link for an instant
            return
        self.heard = time.monotonic()
        word = text.split()[0]
        if word == "STATUS":
            self.set_linked(" linked" in text)
            return
        if word in ("LINKED", "ENDED"):
            self.set_linked(word == "LINKED")
        ended = re.match(r"ENDED \d+ after \d+ s, (\d+) samples", text)
        if ended:
            self.samples += int(ended[1])
        elif word not in ("LINKED", "KEPT", "GONE", "NOT", "PORT"):
            return      # what the chip says when it starts
        what = "ended: " + text.split(": ", 1)[1] if word == "ENDED" and ": " in text else word
        self.counts[what] += 1
        with open(self.file, "a", encoding="utf-8") as f:
            f.write(f"{datetime.datetime.now():%H:%M:%S}  {text}\n")

    def explains_link(self):
        return self.linked or time.monotonic() - self.linked_until < 60


# ---- the standby of the R4

class Sleeper(threading.Thread):
    PUSHES = ("standby: woken", "tare asked")     # what a push says in standby, then awake
    # minutes without an action, with the weights or not, in turn; the added ones are after the standby began
    CYCLES = [(5, True), (5, False), ("off", True), (5, False), (5, True), ("off", False)]

    def __init__(self, bridge, fake, file, event):
        super().__init__(daemon=True)
        self.bridge, self.fake, self.file, self.event = bridge, fake, file, event
        self.results = []

    def ask(self, line):
        """One console line, its answer; tried again while the bridge or the R4 is busy, never after a gesture may have been done."""
        for attempt in range(3):
            connection = http.client.HTTPConnection(self.bridge.address(), 80, timeout=60)
            try:
                connection.request("POST", "/command?c=" + line.replace(" ", "%20"),
                                   headers={"Host": self.bridge.name, "X-Coffee": "1", "Connection": "close", "Content-Length": "0"})
                answer = connection.getresponse()
                text = answer.read().decode("utf-8", "replace").strip()
                if answer.status == 200:
                    break
                text = f"[{answer.status}] {text}"
            except Exception as e:
                text = f"[{type(e).__name__}] {str(e)[:60]}"
            finally:
                connection.close()
            if line.startswith("g"):
                break
            over.wait(5)
        with open(self.file, "a", encoding="utf-8") as f:
            f.write(f"{datetime.datetime.now():%Y-%m-%d %H:%M:%S}  > {line}\n{text}\n")
        return text

    def boiler_off(self):
        return re.search(r"^HEAT \S+ 0\s*$", self.ask("h"), re.M) is not None

    def push(self):
        if not self.boiler_off():
            self.event("R4: the boiler is not said to be off: no push")
            return None
        return self.ask("g push")

    def run(self):
        found = dict(re.findall(r"^SET (standby|screenoff) (\d+)", self.ask("s"), re.M))
        if len(found) != 2 or int(found["standby"]) == 0:
            self.event(f"R4: no standby to try ({found})")
            return
        standby, screen = int(found["standby"]), int(found["screenoff"])
        self.push()
        cycle = 0
        while not over.is_set():
            more, weights = self.CYCLES[cycle % len(self.CYCLES)]
            cycle += 1
            minutes = standby + (screen + 5 if more == "off" else more)
            weights = weights and self.fake is not None
            if self.fake:
                self.fake.wanted = weights
            if over.wait(minutes * 60):
                return
            health = self.ask("p")
            asleep = self.push()
            over.wait(10)
            awake = self.push()
            good = asleep is not None and awake is not None and self.PUSHES[0] in asleep and self.PUSHES[0] not in awake and re.search(r"^(OK|ERR) ", awake, re.M) is not None
            what = f"R4 standby {cycle}: {minutes} min, {'with' if weights else 'without'} weights: " + (
                "woken, as it should" if good else f"NOT AS EXPECTED: {asleep!r} then {awake!r}")
            self.results.append(what)
            self.event(what + " | " + " / ".join(health.splitlines()))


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
    global false_scale
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--host", default="coffee-screen.local")
    parser.add_argument("--out", required=True)
    parser.add_argument("--workers", type=int, default=4)
    parser.add_argument("--skip", default="", help="actions left out: r4_line,journal,half_request...")
    parser.add_argument("--fake-scale", metavar="COM<n>")
    parser.add_argument("--wake", action="store_true", help="the R4 goes to its standby and is woken (boiler switched off only)")
    end_option = parser.add_mutually_exclusive_group(required=True)
    end_option.add_argument("--minutes", type=float)
    end_option.add_argument("--until", help="HH:MM, the next one")
    args = parser.parse_args()

    skipped.update(filter(None, args.skip.split(",")))
    unknown = skipped - {a[1] for a in ACTIONS} - {"journal"}
    if unknown:
        parser.error(f"unknown actions: {', '.join(sorted(unknown))}")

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
    timing.connected = timing.first = None
    state, uptime, free, lowest, largest = read_health(bridge)   # the bridge must answer at the start
    known = starts(bridge.get("/log")[1])
    first_state = state
    event(f"start, until {end:%Y-%m-%d %H:%M}, {args.workers} workers, bridge {state['bridgeVersion']}, uptime {uptime} s, "
          f"free {free} B, lowest {lowest} B, rssi {state['rssi']}")

    with open(path("samples.csv"), "w", encoding="utf-8") as f:
        f.write("time,phase,uptime_s,free_B,lowest_B,largest_B,rssi,r4,scale,requests,errors,median_ms,p95_ms,max_ms\n")

    for _ in range(args.workers):
        threading.Thread(target=worker, args=(bridge,), daemon=True).start()
    threading.Thread(target=ping, args=(bridge,), daemon=True).start()
    written = [0, 0]

    def write_details():
        with lock:
            new, new_pings = records[written[0]:], pings[written[1]:]
            written[0], written[1] = len(records), len(pings)
        clock = lambda t: f"{datetime.datetime.fromtimestamp(t):%d %H:%M:%S.%f}"[:-3]
        empty = lambda v: "" if v is None else v
        with open(path("requests.csv"), "a", encoding="utf-8") as f:
            for start, stop, name, connect_ms, first_ms, error in new:
                f.write(f"{clock(start)},{name},{empty(connect_ms)},{empty(first_ms)},{(stop - start) * 1000:.0f},{empty(error)}\n")
        with open(path("pings.csv"), "a", encoding="utf-8") as f:
            for t, ms in new_pings:
                f.write(f"{clock(t)},{'lost' if ms is None else ms}\n")

    fake = FakeScale(args.fake_scale, path("fake_scale.txt")) if args.fake_scale else None
    false_scale = fake
    if fake:
        import serial   # noqa: F401  (missing: said now, not in a thread)
        fake.start()
        event("false scale on " + args.fake_scale)

    sleeper = Sleeper(bridge, fake, path("r4.txt"), event) if args.wake else None
    if sleeper:
        sleeper.start()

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
        write_details()
        timing.connected = timing.first = None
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
    write_details()
    try:
        state, last_uptime, free, lowest, largest = read_health(bridge)
    except Exception as e:
        event(f"no health read at the end ({type(e).__name__})")
    if fake:
        event(f"false scale: {dict(fake.counts)}, samples of the links that ended {fake.samples}, weights sent to the R4 {state['weightsSent'] - first_state['weightsSent']}, "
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
            *explain_slow(),
            *(["R4:", *["  " + result for result in sleeper.results]] if sleeper else []),
            *(["False scale:", *[f"  {n} x {what}" for what, n in fake.counts.most_common()]] if fake else []),
            "Errors:", *[f"  {n} x {e}" for e, n in errors.most_common(20)],
        ]
    with open(path("report.tmp"), "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")
    os.replace(path("report.tmp"), path("report.txt"))
    event("end: " + reason)


if __name__ == "__main__":
    main()
