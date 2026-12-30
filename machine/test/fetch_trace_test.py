"""tools/mpc/fetch_trace.py on texts made here, and against a false bridge on this PC. Run by test/run.sh; alone: python test/fetch_trace_test.py"""
import contextlib
import http.server
import io
import os
import sys
import tempfile
import threading
import urllib.parse

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools", "mpc"))
import fetch_trace

fetch_trace.FOLLOW_S = 0.01


def step(ms, steps=1, flags=6):
    return "T %d %d 9693 9800 412 385 1840 %d -231 87" % (ms, steps, flags)


def run(*arguments):
    """(status, rows, comments, what was said)"""
    with tempfile.TemporaryDirectory() as folder:
        path = os.path.join(folder, "out.csv")
        said = io.StringIO()
        sys.argv = ["fetch_trace.py", "--out", path] + list(arguments)
        with contextlib.redirect_stdout(said), contextlib.redirect_stderr(said):
            status = fetch_trace.main()
        lines = open(path, encoding="utf-8").read().splitlines() if os.path.exists(path) else []
    rows = [x for x in lines if not x.startswith("#")]
    return status, rows[1:], [x for x in lines if x.startswith("#")], said.getvalue()


def from_text(text, *more):
    with tempfile.TemporaryDirectory() as folder:
        path = os.path.join(folder, "saved.txt")
        with open(path, "w", encoding="utf-8", newline="") as f:
            f.write(text)
        return run("--file", path, *more)


def values():
    status, rows, about, said = from_text(step(812300, flags=7) + "\r\n" + step(812551, 1, 56) + "\r\n", "--hood", "closed", "--tank", "21.5", "--note", "a, note", "--date", "2027-01-05")
    assert status == 0 and "2 steps in 1 segment(s), 0 line(s) skipped" in said and "0 gap(s)" in said and "1 restart(s)" in said, said
    assert rows == ["1,812300,1,96.93,98.00,0.412,0.385,1.840,1,1,1,0,0,0,-23.1,8.7", "1,812551,1,96.93,98.00,0.412,0.385,1.840,0,0,0,1,1,1,-23.1,8.7"], rows
    assert about[1:] == ["# date: 2027-01-05", "# hood: closed", "# tank_c: 21.5", "# note: a, note"], about


def broken_text():
    good = step(1000)
    text = "\n".join([good, step(1250)[:20], step(1500), "x" + good, good + " 5", good.replace("9693", "96.3"), good.replace("412", "1412"), step(1500, flags=64), "TARE", step(1750)[2:],
                      step(1750), step(2000)])   # the last one has no end: it may be cut
    status, rows, _, said = from_text(text)
    assert status == 0 and [x.split(",")[1] for x in rows] == ["1000", "1500", "1750"], rows
    assert "9 line(s) skipped" in said and "1 gap(s) (1 steps missing)" in said, said
    status, rows, _, said = from_text("nothing\n")
    assert status == 1 and not rows and "Is the trace on" in said


def gaps_and_segments():
    # late passes are no gap; a restart comes after a hole of its own; the clock that goes back is a new segment, with or without its marker
    times = [step(1000), step(1330), step(1500), step(2260, 3), step(2500), step(3500), step(9000, 1, 7), "# 0", step(9250), step(9500), step(400, 1, 7), "# 1798000000", "# 1798000100", step(500)]
    status, rows, about, said = from_text("\n".join(times) + "\n")
    assert [x.split(",")[0] for x in rows] == ["1"] * 7 + ["2"] * 2 + ["3", "4"], rows
    assert "1 gap(s) (3 steps missing)" in said and "4 segment(s)" in said and "2 restart(s)" in said, said
    assert sum("connected 20" in x for x in about) == 2 and sum("unknown time" in x for x in about) == 1


class Bridge(http.server.BaseHTTPRequestHandler):
    text, oldest, piece, failures, asked = "", 0, 200, 0, []

    def log_message(self, *_):
        pass

    def do_GET(self):
        kind = type(self)
        url = urllib.parse.urlparse(self.path)
        assert url.path == "/temp"
        position = int(urllib.parse.parse_qs(url.query)["from"][0])
        kind.asked.append(position)
        if kind.failures > 0:
            kind.failures -= 1
            self.connection.close()
            return
        lost = position < kind.oldest or position > len(kind.text)
        if lost:
            position = kind.oldest
        body = kind.text[position:position + kind.piece]
        body = body[:body.rfind("\n") + 1]
        self.send_response(200)
        for name, value in (("X-Next", position + len(body)), ("X-Total", len(kind.text)), ("X-Lost", int(lost)), ("Content-Length", len(body))):
            self.send_header(name, str(value))
        self.end_headers()
        self.wfile.write(body.encode("ascii"))


def from_the_bridge():
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Bridge)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    address = "127.0.0.1:%d" % server.server_port
    lines = [step(1000 + 250 * i) + "\n" for i in range(100)]
    Bridge.text = "".join(lines)
    try:
        status, rows, _, said = run("--bridge", address)
        assert status == 0 and len(rows) == 100 and "0 gap(s)" in said and "lost" not in said and "Next position: %d" % len(Bridge.text) in said, said
        # a first read of a ring that has turned: from the oldest line, not a loss; a cut connection is tried again
        Bridge.oldest, Bridge.failures = len("".join(lines[:40])), 2
        status, rows, _, said = run("--bridge", address)
        assert status == 0 and len(rows) == 60 and "lost" not in said, said
        # a position the bridge no longer has
        status, rows, about, said = run("--bridge", address, "--from", "50")
        assert status == 0 and len(rows) == 60 and "text lost in the bridge 1 time(s)" in said and any("no longer" in x for x in about), said
        # nothing new
        status, rows, _, said = run("--bridge", address, "--from", str(len(Bridge.text)))
        assert status == 1 and not rows and "No step" in said
        # nobody answers: said, with what was read
        fetch_trace.TRIES, Bridge.failures = 2, 1000
        status, rows, _, said = run("--bridge", address)
        assert status == 1 and "does not answer" in said
    finally:
        server.shutdown()


values()
broken_text()
gaps_and_segments()
from_the_bridge()
print("ALL OK")
