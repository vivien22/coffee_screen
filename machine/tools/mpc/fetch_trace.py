"""Makes a CSV of records/ from the trace of the boiler regulator: every step of the LQG, with what it was given and what it answered.

  curl -X POST -H "X-Coffee: 1" "http://coffee-screen.local/command?c=t%201"      turns the trace on (off after a restart of the R4; "t 0": off)
  python fetch_trace.py --hood closed --tank 21.5 --note "blank shot"             all that the bridge has kept (about 3 h)
  python fetch_trace.py --follow                                                  the same, then what comes, until Ctrl+C
  python fetch_trace.py --file saved.txt --date 2027-01-05                        from a text saved before (curl of /temp, or of a serial line)

The lines are those of machine/src/console/ConsoleEvents.h ("T ..."), the bridge gives them by GET /temp (bridge/README.md). It only reads. A record that
exists is not overwritten. Columns: `segment` changes when the clock of the R4 may have started again, or when the bridge had already dropped some of the
text; `ms` is that clock; `steps` the steps of the model made at that moment. A line that is not whole is counted and skipped. A gap is a step (or
more) of the model that has no line, seen by the jump of `ms`: the replay of the observer is not exact any more from there on.
"""
import argparse
import datetime
import os
import sys
import time
import urllib.error
import urllib.request

RECORDS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "records")
STEP_MS = 250                    # SENSOR_PERIOD_MS, one step of the model
FLAGS = ("restarted", "heat_allowed", "heat_water", "cooldown", "probe_silent", "full_power")   # bit 0 first
COLUMNS = ("segment", "ms", "steps", "probe_c", "setpoint_c", "applied", "asked", "flow_ml_s") + FLAGS + ("d_w", "m_w_per_ml_s")
FOLLOW_S = 5                     # between two reads once up to date
TRIES = 5


class Parser:
    """The rows of the CSV from the text, given in pieces cut anywhere"""

    def __init__(self):
        self.rows = []           # taken by the caller, as text
        self.rest = ""
        self.segment = 1
        self.used = False        # the segment has a line
        self.last_ms = None
        self.lines = self.bad = self.gaps = self.missing = self.restarts = self.losses = 0

    def new_segment(self, comment):
        if self.used:
            self.segment += 1
            self.used = False
        self.last_ms = None
        if comment:
            self.rows.append("# segment %d: %s" % (self.segment, comment))

    def lost(self):
        """Some text is missing before what comes next"""
        self.losses += 1
        self.rest = ""
        self.new_segment("the text before it was no longer in the bridge")

    def feed(self, text):
        *lines, self.rest = (self.rest + text).split("\n")
        for line in lines:
            self.line(line.rstrip("\r"))

    def end(self):
        """The text is over: a last line without its end may be cut"""
        if self.rest.strip():
            self.bad += 1
        self.rest = ""

    def line(self, line):
        if not line.strip():
            return
        if line.startswith("# ") and line[2:].isdecimal():
            seconds = int(line[2:])
            self.new_segment("connected " + (datetime.datetime.fromtimestamp(seconds).strftime("%Y-%m-%d %H:%M:%S") if seconds else "at an unknown time"))
            return
        fields = line.split(" ")
        try:
            if fields[0] != "T" or len(fields) != 11 or not all(x.isascii() and x.lstrip("-").isdecimal() for x in fields[1:]):
                raise ValueError
            ms, steps, probe, setpoint, applied, asked, flow, flags, d, m = (int(x) for x in fields[1:])
            if ms < 0 or steps < 1 or not 0 <= applied <= 1000 or not 0 <= asked <= 1000 or not 0 <= flags < 1 << len(FLAGS):
                raise ValueError
        except ValueError:
            self.bad += 1
            return
        if self.last_ms is not None and ms < self.last_ms:
            self.new_segment("the clock of the R4 went back")
        restarted = flags & 1
        self.restarts += restarted
        if self.last_ms is not None and not restarted:   # (a restart comes after a hole of its own: no step was due in it)
            missing = round((ms - self.last_ms) / STEP_MS) - steps
            if missing > 0:
                self.gaps += 1
                self.missing += missing
        self.last_ms = ms
        self.used = True
        self.lines += 1
        self.rows.append(",".join(["%d,%d,%d,%.2f,%.2f,%.3f,%.3f,%.3f" % (self.segment, ms, steps, probe / 100, setpoint / 100, applied / 1000, asked / 1000, flow / 1000)] +
                                  ["%d" % (flags >> bit & 1) for bit in range(len(FLAGS))] + ["%.1f,%.1f" % (d / 10, m / 10)]))

    def summary(self):
        text = "%d steps in %d segment(s), %d line(s) skipped (cut or malformed), %d gap(s) (%d steps missing), %d restart(s) of the model" % (
            self.lines, self.segment if self.used else self.segment - 1, self.bad, self.gaps, self.missing, self.restarts)
        if self.losses:
            text += ", text lost in the bridge %d time(s)" % self.losses
        return text


def read_piece(address, position):
    """(text, next position, total, lost) of GET /temp"""
    with urllib.request.urlopen("http://%s/temp?from=%d" % (address, position), timeout=15) as answer:
        text = answer.read().decode("ascii", "replace")
        return text, int(answer.headers["X-Next"]), int(answer.headers["X-Total"]), answer.headers["X-Lost"] == "1"


def fetch(address, position, follow, parser, write):
    """Reads until up to date (follow: until Ctrl+C). The position to go on from, and whether the bridge answered to the end"""
    first, failed = True, 0
    while True:
        try:
            text, following, total, lost = read_piece(address, position)
        except (OSError, urllib.error.URLError, TypeError, ValueError) as error:   # (TypeError: an answer without the headers)
            failed += 1
            if isinstance(error, urllib.error.HTTPError) or (not follow and failed >= TRIES):
                print("The bridge does not answer (%s): %s" % (address, error), file=sys.stderr)
                return position, False
            time.sleep(min(failed, FOLLOW_S))
            continue
        failed = 0
        if lost and not (first and position == 0):        # (a first read from 0 takes what there is)
            parser.lost()
        first = False
        parser.feed(text)
        write()
        position = following
        if following >= total or not text:
            if not follow:
                return position, True
            time.sleep(FOLLOW_S)


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("--bridge", default="coffee-screen.local", help="its name or address")
    a.add_argument("--file", help="a saved text instead of the bridge")
    a.add_argument("--from", dest="position", type=int, default=0, help="position to start from (the one a run before gave), 0: the oldest there is")
    a.add_argument("--follow", action="store_true", help="goes on until Ctrl+C")
    a.add_argument("--out", help="the CSV (default: records/trace_<date>_<time>.csv)")
    a.add_argument("--date", default=None, help="YYYY-MM-DD, or what is known of it (default: today, unknown with --file)")
    a.add_argument("--hood", choices=("open", "closed", "unknown"), default="unknown")
    a.add_argument("--tank", default="unknown", help="water of the tank, C")
    a.add_argument("--note", default="")
    o = a.parse_args()
    if o.file and o.follow:
        a.error("--follow is for the bridge, not for a file")

    now = datetime.datetime.now()
    date = o.date or ("unknown" if o.file else now.strftime("%Y-%m-%d"))
    path = o.out or os.path.join(RECORDS, now.strftime("trace_%Y-%m-%d_%H%M%S.csv"))
    parser = Parser()
    complete = True
    with open(path, "x", encoding="utf-8", newline="\n") as f:
        f.write("# trace: boiler regulator, one line per step (T lines of the R4, machine/src/console/ConsoleEvents.h)\n")
        f.write("# date: %s\n# hood: %s\n# tank_c: %s\n# note: %s\n%s\n" % (date, o.hood, o.tank, o.note, ",".join(COLUMNS)))

        def write():
            f.write("".join(row + "\n" for row in parser.rows))
            f.flush()
            parser.rows = []

        try:
            if o.file:
                with open(o.file, encoding="ascii", errors="replace", newline="") as saved:
                    for text in iter(lambda: saved.read(1 << 16), ""):
                        parser.feed(text)
                        write()
            else:
                position, complete = fetch(o.bridge, o.position, o.follow, parser, write)
                print("Next position: %d" % position)
        except KeyboardInterrupt:
            pass
        parser.end()
        write()
    print("%s: %s" % (path, parser.summary()))
    if parser.lines == 0:
        os.remove(path)
        print("No step in it: the file is removed. Is the trace on (console line t 1)?", file=sys.stderr)
        return 1
    return 0 if complete else 1


if __name__ == "__main__":
    sys.exit(main())
