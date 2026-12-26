# The simulator driven by a script, over its page interface: what check_simulator.py and trials_simulator.py share.
import http.client
import json
import os
import re
import socket
import struct
import subprocess
import time

SIZE = 240
FRAME_BYTES = SIZE * SIZE * 2
# Not the port of a simulator that is being used. TRIALS_PORT gives another one: two runs at once on this PC must not share it
PORT = int(os.environ.get("TRIALS_PORT", "8249"))

failures = 0


def report(good, text):
    global failures
    failures += not good
    print(("ok   " if good else "FAIL ") + text, flush=True)
    return good


def raw_pixels(data):
    return struct.unpack("<%dH" % (SIZE * SIZE), data)


# The colors of pixels in RGB565 as to_png.py gives them
def colors_of(data):
    return [((p >> 11) * 255 // 31, ((p >> 5) & 0x3F) * 255 // 63, (p & 0x1F) * 255 // 31) for p in raw_pixels(data)]


class Simulator:
    def __init__(self, program, page, journal=None):
        # Taken: the program would end, but this script would by then be driving the simulator that has the port
        with socket.socket() as probe:
            if os.name == "posix":   # Linux refuses the port for a minute after a simulator that has ended (pc.cpp): only one that listens counts
                probe.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
            try:
                probe.bind(("127.0.0.1", PORT))
            except OSError:
                raise SystemExit("FAIL the port %d is taken: another run? (TRIALS_PORT, or SCREENS_PORT for tools/check.sh)" % PORT)
        self.process = subprocess.Popen([program, str(PORT), page, ""] + ([journal] if journal else []))   # (no data flash kept)
        for _ in range(100):
            try:
                self.connection = http.client.HTTPConnection("127.0.0.1", PORT, timeout=60)
                self.connection.connect()
                if self.process.poll() is None:   # (else another one has the port)
                    return
            except OSError:
                pass
            time.sleep(0.05)
        self.stop()
        raise SystemExit("the simulator does not answer")

    def stop(self):
        self.process.kill()   # this process alone

    def request(self, method, path, body=None):
        self.connection.request(method, path, body)
        return self.connection.getresponse().read()

    def do(self, *things):
        for words in things:
            reply = self.request("POST", "/do", words)
            if reply != b"ok":
                raise SystemExit("%s: %s" % (words, reply))

    # The pixels as they are in the controller of the screen: RGB565, two bytes each
    def raw_frame(self):
        return self.request("GET", "/frame")[:FRAME_BYTES]

    # The colors of the pixels as to_png.py gives them, and the state
    def frame(self):
        data = self.request("GET", "/frame")
        return colors_of(data[:FRAME_BYTES]), json.loads(data[FRAME_BYTES:])

    def state(self):
        return json.loads(self.request("GET", "/frame")[FRAME_BYTES:])

    # ----- Step by step: the machine is paused between two orders, so that a trial does not depend on the speed of the PC -----

    # That long on the clock of the machine, as fast as the PC can; the machine as it is then (trace.h)
    def go(self, ms):
        return json.loads(self.request("POST", "/go", str(ms)))

    # The same, but it may stop in the middle of a drawing ("halfDrawn"), and it stops sooner at the end of each pass that drew ("clock": where it is)
    def step(self, ms):
        return json.loads(self.request("POST", "/step", str(ms)))

    # Until the machine is so; None when it was not within that time
    def go_until(self, wanted, seconds, step_ms=50):
        for _ in range(int(seconds * 1000 / step_ms)):
            now = self.go(step_ms)
            if wanted(now):
                return now
        return None

    def trace(self):
        return json.loads(self.request("GET", "/trace"))

    # What the machine answers to a line of its console
    def ask(self, line, ms=300):
        self.request("GET", "/console")
        self.do("console " + line)
        self.go(ms)
        return self.request("GET", "/console").decode()

    # The settings of a profile and of the machine, by name
    def settings(self, slot=None):
        text = self.ask("s" if slot is None else "s @%d" % slot)
        return {name: float(value) for name, value in re.findall(r"^SET (\w+) (-?[\d.]+)", text, re.M)}
