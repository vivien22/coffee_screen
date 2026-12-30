"""tools/mapping/flash_backup.py against machines made here: the R4 behind its bridge, the ESP32 by its web server, and by a USB port that is not one. What the
real board, its Wi-Fi and its USB do is not proven. Run by test/run.sh; alone: python test/flash_backup_test.py"""
import contextlib
import http.server
import io
import json
import os
import re
import struct
import sys
import tempfile
import threading
import types
import urllib.parse
import zlib

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools", "mapping"))
import flash_backup

CURVE = b"CRV1" + struct.pack("<I", zlib.crc32(b"the rest")) + b"the rest"

flash_backup.QUIET_S = 0.02
flash_backup.FIRST_ANSWER_S = 0.1
flash_backup.ANSWER_TIMEOUT_S = 0.3

FIRMWARE = [("current_auto", 0, "Ascaso"), ("manual", 2, "Manual"), ("flat", 6, "Flat"), ("clean", None, "Clean")]   # id, slot, name


def profile(name, slot, title, **more):
    entry = {"id": name, "shortName": title, "utility": slot is None}
    if slot is not None:
        entry["slot"] = slot
    entry.update(more)
    return json.dumps(entry, indent=2, ensure_ascii=False).encode("utf-8")


class Machine:
    """The console of a machine and, for the ESP32, its profiles (storage/ProfileFilesXiao)"""

    def __init__(self, esp32=True):
        self.esp32 = esp32
        self.values = {("machine", "flush"): "5", ("machine", "boiler"): "0"}
        self.opv, self.zero = None, "0.1000"
        self.places = {}          # id: [slot, name, text, origin, problem]
        for name, slot, title in FIRMWARE:
            self.places[name] = [slot, title, profile(name, slot, title), "firmware", ""]
            self.blank(slot)
        self.refused = set()      # the names of the values it does not take
        self.asleep = 0           # the lines it misses at the start
        self.damaged = None       # the path of a curve that comes damaged
        self.cut = None           # the command, or the path, whose answer loses its end
        self.busy = False
        self.busy_after = None    # it begins to work after as many changes
        self.changes = 0          # values and profiles written
        self.lines = []

    def blank(self, slot):
        if slot is not None:
            self.values.update({(slot, "temp"): "92", (slot, "loss"): "50.0"})

    def changed(self):
        self.changes += 1
        if self.changes == self.busy_after:
            self.busy = True

    def slots(self):
        return {place[0]: place[1] for place in self.places.values() if place[0] is not None}

    # ----- The console

    def set_lines(self, where):
        return "".join("SET %s %s 0 100 50 0\r\n" % (name, value) for (place, name), value in self.values.items() if place == where)

    def answer(self, line):
        self.lines.append(line)
        if self.asleep:
            self.asleep -= 1
            return ""
        words = line.split()
        listing = re.match(r"s(?: @(\d))?$", line)
        if listing:
            slot = int(listing.group(1) or 0)
            if slot not in self.slots():
                return "ERR unknown profile\r\n"
            text = ("SETTINGS\r\n" + "".join("PROFILE %d %d %s\r\n" % (s, s == 0, name) for s, name in self.slots().items()) + "EDIT %d\r\n" % slot
                    + self.set_lines(slot) + "MACHINE\r\n" + self.set_lines("machine") + "END\r\n")
        elif words[:1] == ["s"]:
            where = int(words.pop(1)[1:]) if words[1][0] == "@" else "machine"
            name, value = words[1:]
            if where != "machine" and where not in self.slots():
                return "ERR unknown profile\r\n"
            if self.busy:
                return "ERR busy\r\n"
            if name == "defaults":
                assert value == "2", "all the settings of a profile would be lost"
                return "ERR bad value\r\n"
            if name in self.refused:
                return "ERR out of range\r\n"
            if name == "opv":
                self.opv = value
            else:
                self.values[(where, name)] = value
            self.changed()
            return "OK %s %s\r\n" % (name, value)
        else:
            text = {"b": "PRESSURE 0.00 bar | zero %s | OPV stored %s\r\n" % (self.zero, self.opv + " bar" if self.opv else "none"),
                    "v": "VERSION abcdef0 2026-12-29 10:00\r\nUPTIME 1\r\n", "p": "PERF\r\nBOOT power-on\r\n",
                    "j": "JOURNAL\r\n#1 USER\r\n#0 USER\r\nCURVE #1 500 ms\r\nEND\r\n"}.get(line, "")
        return text[:-8] if line == self.cut else text

    # ----- The web server

    def listed(self):
        return [{"id": name, "slot": slot or 0, "name": title, "label": title, "utility": slot is None, "from": origin, "shown": True, "problem": problem}
                for name, (slot, title, _, origin, problem) in self.places.items()]

    def get(self, path):
        if path == "/state":
            state = {"r4": True, "usb": "none, the machine is this board" if self.esp32 else "connected", "bridgeVersion": "x"}
            return 200, json.dumps(dict(state, machineOff=False) if self.esp32 else state).encode()
        if not self.esp32 and path == "/fast":
            return 200, b"12 1767000000 9\n11 0 9\n"
        if not self.esp32 and path.startswith("/fast?n="):
            return 200, b"S 0 0 0 0"
        if self.esp32 and path in ("/curve?n=1", "/curve?n=0"):
            return 200, CURVE[:-1] + b"x" if path == self.damaged else CURVE
        if self.esp32 and path == "/profiles":
            return 200, json.dumps(self.listed()).encode()
        if self.esp32 and path.startswith("/profiles?id="):
            place = self.places.get(path[13:])
            return (404, b"No profile\n") if place is None else (200, place[2]) if place[2] else (410, b"its file is gone\n")
        return 404, b"Not found"

    def post(self, path, body):
        if path.startswith("/command?c="):
            text = self.answer(urllib.parse.unquote(path[11:])).encode()
            return (206 if urllib.parse.unquote(path[11:]) == self.cut else 200 if text else 504), text
        if not self.esp32:
            return 404, b"Not found"
        if self.busy:
            return 409, b"The machine is in use: nothing was changed.\n"
        if path.startswith("/profiles/remove?id="):
            place = self.places.pop(path[20:], None)
            if place is None or path[20:] == "current_auto":
                return 400, b'{"field":"id","why":"no"}'
            for key in [key for key in self.values if key[0] == place[0]]:
                del self.values[key]
            self.changed()
            return 200, b"OK\n"
        if path != "/profiles":
            return 404, b"Not found"
        sent = json.loads(body.decode("utf-8"))
        name, slot = sent["id"], sent.get("slot")
        if slot is None and not sent["utility"]:
            slot = min(set(range(9)) - set(self.slots()))
        old = self.places.get(name)
        if name in self.refused or (old and old[0] != slot) or (not old and slot is not None and slot in self.slots()):
            return 400, b'{"field":"slot","why":"belongs to another profile"}'
        self.places[name] = [slot, sent["shortName"], body, "file", ""]
        if not old:
            self.blank(slot)
        self.changed()
        return 200, b"OK\n"


class Handler(http.server.BaseHTTPRequestHandler):
    machine = None

    def log_message(self, *_):
        pass

    def say(self, answer):
        status, body = answer
        self.send_response(status)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body[:-1] if self.path == self.machine.cut else body)
        self.close_connection = True

    def do_GET(self):
        self.say(self.machine.get(self.path))

    def do_POST(self):
        body = self.rfile.read(int(self.headers.get("Content-Length", 0)))
        if self.headers.get("X-Coffee") != "1" or "form" in self.headers.get("Content-Type", ""):   # (a form: the core gives no body to the handler)
            self.say((403, b"Use POST with the header X-Coffee: 1\n"))
        else:
            self.say(self.machine.post(self.path, body))


class Port:
    """serial.Serial, as far as the tool uses it. The answers come in small pieces, some reads give nothing."""
    machine = None

    def __init__(self):
        self.waiting, self.typed, self.reads, self.dtr, self.rts = b"", b"", 0, True, True

    def open(self):
        assert not self.dtr and not self.rts, "the ESP32 would restart"
        if self.port != "COM7":
            raise OSError("no such port")

    def close(self):
        pass

    def reset_input_buffer(self):
        self.waiting = b""

    def write(self, data):
        self.typed += data
        while b"\n" in self.typed:
            line, self.typed = self.typed.split(b"\n", 1)
            if line:
                self.waiting += self.machine.answer(line.decode()).encode()

    def read(self, size):
        self.reads += 1
        if self.reads % 3 == 0:
            return b""
        piece, self.waiting = self.waiting[:7], self.waiting[7:]
        return piece


USB = ("--port", "COM7")
WIFI = ("--esp32",)
PORTS = types.SimpleNamespace(comports=lambda: [types.SimpleNamespace(device="COM7", vid=0x303A)])


def run(machine, *arguments, agrees=None):
    """(the error or 0, what it printed). agrees: the answer to the question; None: it must not be asked"""
    Port.machine = Handler.machine = machine
    flash_backup.serial = types.SimpleNamespace(Serial=Port, tools=types.SimpleNamespace(list_ports=PORTS))
    out = io.StringIO()

    def ask(question):
        assert agrees is not None, "asked: " + question
        return agrees
    flash_backup.input = ask   # (a global of the tool, before the one of the language)
    try:
        with contextlib.redirect_stdout(out):
            flash_backup.main(list(arguments))
        code = 0
    except SystemExit as stop:
        code = stop.code or 0
    finally:
        del flash_backup.input
    return code, out.getvalue()


def restored(machine, *arguments, **options):
    code, text = run(machine, "restore", *arguments, **options)
    assert code == 0 and "The machine has what is in the backup" in text, (code, text)
    return text


def stopped(words, machine, *arguments, **options):
    """It stops with these words, and the machine is as it was"""
    before = json.dumps([str(machine.values), str(machine.places), machine.opv])
    code, text = run(machine, *arguments, **options)
    assert "STOPPED" in str(code) and words in str(code) + text, (code, text)
    assert json.dumps([str(machine.values), str(machine.places), machine.opv]) == before, "something was changed"


def r4_used():
    machine = Machine(esp32=False)
    machine.values.update({(0, "temp"): "93", (6, "loss"): "38.0", ("machine", "flush"): "7"})
    machine.opv = "10.51"
    return machine


def esp32_used():
    """Flat removed, a profile of the owner in its slot and another one, Ascaso changed, a utility of the owner"""
    machine = Machine()
    del machine.places["flat"]
    for name, slot, title in (("mine", 6, "Mine"), ("late", 4, "Late"), ("current_auto", 0, "Ascaso"), ("rinse", None, "Rinse")):
        machine.places[name] = [slot, title, profile(name, slot, title, _note="é"), "file", ""]
        machine.blank(slot)
    machine.places["late"][2] = profile("late", None, "Late", utility=False)   # (a profile sent without its slot)
    machine.values.update({(6, "temp"): "88", (4, "loss"): "41.0", ("machine", "flush"): "9"})
    machine.opv, machine.zero = "10.10", "0.1012"
    return machine


def same(one, other):
    places = [{name: (place[0], json.loads(place[2])["shortName"], place[3]) for name, place in machine.places.items()} for machine in (one, other)]
    return one.values == other.values and one.opv == other.opv and places[0] == places[1]


def test_r4_to_esp32(folder, where):
    """As at the port: saved through the bridge, set in the ESP32 by its Wi-Fi or its USB"""
    backup = os.path.join(folder, "r4" + where[0])
    r4 = r4_used()
    code, text = run(r4, "save", backup)
    assert code == 0 and "9 values" in text and "MISSING" not in text, (code, text)
    code, _ = run(r4, "save", backup)
    assert "not overwritten" in str(code)

    board = Machine()
    text = restored(board, backup, *where, agrees="y")
    assert board.values == r4.values and board.opv == "10.51" and "4 set, 0 refused, 0 different" in text, text
    board.lines, board.changes = [], 0
    restored(board, backup, *where)   # nothing to change: no question, nothing sent
    assert board.changes == 0

    # a value refused is said, the others are set
    board = Machine()
    board.refused = {"loss"}
    code, text = run(board, "restore", backup, "--yes", *where)
    assert code == 1 and "1 refused, 1 different" in text and "DIFFERENT slot 6 loss: saved 38.0" in text and board.opv == "10.51", (code, text)

    # a slot that is another profile there: its values are left, and said
    board = Machine()
    board.places["flat"][1], board.places["flat"][0:1] = "Other", [6]
    code, text = run(board, "restore", backup, "--yes", *where)
    assert code == 1 and "the values of the slot 6: Flat in the backup, Other" in text and board.values[(6, "loss")] == "50.0" and board.opv == "10.51", text


def test_old_backup(folder):
    """The folders of before 2026-12-29: text files alone"""
    old = os.path.join(folder, "old")
    os.mkdir(old)
    r4 = r4_used()
    for name, line in [("s", "s"), ("s_0", "s @0"), ("s_2", "s @2"), ("s_6", "s @6"), ("b", "b"), ("v", "v"), ("p", "p"), ("j", "j")]:
        with open(os.path.join(old, name + ".txt"), "w", encoding="utf-8", newline="\n") as out:
            out.write(r4.answer(line).replace("\r", ""))
    board = Machine()
    restored(board, old, "--yes", *WIFI)
    assert board.values == r4.values and board.opv == "10.51"

    with open(os.path.join(old, "s_6.txt"), "r+", encoding="utf-8") as cut:
        cut.truncate(120)
    stopped("s_6.txt is cut", Machine(), "restore", old, "--yes", *WIFI)
    os.remove(os.path.join(old, "s_6.txt"))
    stopped("s_6.txt is not there", Machine(), "restore", old, "--yes", *WIFI)
    board = Machine()
    code, text = run(board, "restore", old, "--yes", "--partial", *WIFI)
    assert code == 1 and "NOT restored whole" in text and board.values[(0, "temp")] == "93" and board.opv == "10.51"


def test_esp32(folder):
    backup = os.path.join(folder, "esp32")
    used = esp32_used()
    code, text = run(used, "save", backup, *WIFI)
    assert code == 0 and "MISSING" not in text and "6 profiles" in text, (code, text)
    with open(os.path.join(backup, "summary.txt"), encoding="utf-8") as file:
        text = file.read()
    for words in ("mine", "removed from the machine: flat", "0.1012", "Slot 6, Mine: temp 88", "2 lines of journal and 1 curves", "2 whole curves (curves/<n>.bin)", "abcdef0"):
        assert words in text, (words, text)
    with open(os.path.join(backup, "profiles", "mine.json"), "rb") as file:
        assert file.read() == used.places["mine"][2]
    with open(os.path.join(backup, "curves", "1.bin"), "rb") as file:
        assert file.read() == CURVE
    code, text = run(used, "list", backup)
    assert code == 0 and "The backup is whole" in text
    code, text = run(used, "list")
    assert code == 0

    # on a new board. The question first: no, then nothing is written
    stopped("not agreed", Machine(), "restore", backup, *WIFI, agrees="")
    board = Machine()
    board.values[(6, "temp")] = "88"   # (right already, but lost when the slot changes hands)
    text = restored(board, backup, *WIFI, agrees="o")
    assert same(board, used), text
    assert "REMOVE the profile flat" in text and "zero of the pressure (0.1012" in text
    board.changes = 0
    restored(board, backup, *WIFI)
    assert board.changes == 0

    # a profile that is only on the machine stays; one that is in the way goes, and it is said before the question
    board = Machine()
    board.places["new"], board.places["guest"] = [8, "New", profile("new", 8, "New"), "file", ""], [4, "Guest", profile("guest", 4, "Guest"), "file", ""]
    board.blank(8), board.blank(4)
    text = restored(board, backup, *WIFI, "--yes")
    assert "new" in board.places and "left as it is, the profile new" in text
    assert "guest" not in board.places and "REMOVE the profile guest (in the way of late, slot 4)" in text

    # used while it is written: what is done and what is not is said, and the same line ends the work
    for after in (1, 3, 6, 8):
        board = Machine()
        board.busy_after = after
        code, text = run(board, "restore", backup, "--yes", *WIFI)
        assert "STOPPED" in str(code) and "in use" in str(code) and "not finished" in str(code) and "REFUSED" not in text and board.changes == after, (after, code, text)
        done, todo = re.search(r"DONE: (.*)\nNOT DONE, or not known: (.*)", text).groups()
        assert len(done.split(", ")) >= after and "remove flat" in done and "opv" in todo, (done, todo)
        board.busy = False
        restored(board, backup, "--yes", *WIFI)
        assert same(board, used)

    # in use from the start; a profile refused; the values of its slot do not go to another
    board = Machine()
    board.busy = True
    stopped("in use", board, "restore", backup, "--yes", *WIFI)
    stopped("in use", board, "save", os.path.join(folder, "never"), *WIFI)
    board = Machine()
    board.refused = {"mine"}
    code, text = run(board, "restore", backup, "--yes", *WIFI)
    assert code == 1 and "REFUSED, the profile mine" in text and "DIFFERENT, the profile mine" in text and "unknown profile" not in text and (6, "temp") not in board.values, text

    # the wrong machine, both ways
    stopped("backup of the ESP32", Machine(esp32=False), "restore", backup, "--yes")
    stopped("is not the machine", Machine(esp32=False), "restore", backup, "--yes", *WIFI)

    # by the USB: the values, and what is missing is said
    usb = os.path.join(folder, "by_usb")
    code, text = run(used, "save", usb, *USB)
    assert code == 0 and "MISSING: the profiles" in text
    code, text = run(used, "list", usb)
    assert code == 0 and "The backup is whole" not in text and "not complete" in text, text
    code, text = run(Machine(), "restore", usb, "--yes", *USB)
    assert "MISSING from the backup itself: the profiles" in text, (code, text)
    whole = Machine()
    whole.places = dict(used.places)   # (the same profiles in the same slots: all the values can go back, the backup still lacks the profiles)
    code, text = run(whole, "restore", usb, "--yes", *USB)
    assert code == 0 and "MISSING from the backup itself" in text and "not complete" in text, (code, text)
    board = Machine()
    code, text = run(board, "restore", backup, "--yes", *USB)
    assert code == 1 and "the USB cannot write them" in text and "the values of the slot 6: Mine in the backup, Flat on" in text and board.values[(6, "temp")] == "92"
    assert board.values[("machine", "flush")] == "9" and board.opv == "10.10"

    # a profile whose file is lost: saved without it, and said; the others are restored
    broken = esp32_used()
    broken.places["mine"][2:] = [b"", "none", "its file is gone"]
    lost = os.path.join(folder, "lost")
    code, text = run(broken, "save", lost, *WIFI)
    assert code == 0 and "MISSING: the profile mine" in text
    board = Machine()
    code, text = run(board, "restore", lost, "--yes", *WIFI)
    assert code == 1 and "NOT RESTORED, the profile mine" in text and "late" in board.places


def test_damaged(folder):
    """A file changed, one that is gone, the list itself: refused before anything is written"""
    for number, (name, damage) in enumerate((("s_6.txt", b"SET temp 88"), ("profiles/mine.json", b"Mine"), ("s.txt", None), ("backup.json", b"sha256"), ("b.txt", None))):
        backup = os.path.join(folder, "damaged_%d" % number)
        assert run(esp32_used(), "save", backup, *WIFI)[0] == 0
        path = os.path.join(backup, name)
        if damage:
            with open(path, "rb") as file:
                data = file.read()
            assert damage in data
            with open(path, "wb") as file:
                file.write(data.replace(damage, damage[:-1] + b"9"))
        else:
            os.remove(path)
        stopped("damaged" if damage else "is not there", Machine(), "restore", backup, "--yes", *WIFI)
        if name != "backup.json":
            code, text = run(Machine(), "list", backup)
            assert "WRONG: " in text and "is whole" not in text, text
        if number == 0:
            code, text = run(Machine(), "restore", backup, "--yes", "--partial", *WIFI)
            assert code == 1 and "88" not in text, "the values of a damaged file are not used"
    empty = os.path.join(folder, "empty")
    os.mkdir(empty)
    stopped("is not a backup", Machine(), "restore", empty, "--yes", *WIFI)
    assert "no folder" in str(run(Machine(), "restore", empty + "x", *WIFI)[0])


def test_cut(folder):
    """An answer cut on the way: nothing is saved, nothing is set"""
    good = os.path.join(folder, "esp32")
    other = os.path.join(folder, "cut")
    for where in (WIFI, USB):
        for name in ("s", "s @6", "j", "b") + (("/profiles", "/profiles?id=mine") if where == WIFI else ()):
            used = esp32_used()
            used.cut = name
            stopped("", used, "save", other, *where)
            assert not os.path.exists(other) and not os.path.exists(other + ".part"), name
            if name != "j" and name != "/profiles?id=mine":
                board = Machine()
                board.cut = name
                stopped("", board, "restore", good, "--yes", *where)
    used = esp32_used()
    used.cut = "/curve?n=1"   # only to be read: the backup goes on without it
    code, text = run(used, "save", other, *WIFI)
    assert code == 0 and "MISSING: whole curves" in text

    used = esp32_used()
    used.damaged = "/curve?n=0"
    code, text = run(used, "save", other + "2", *WIFI)
    assert code == 0 and "MISSING: the curve of the coffee 0" in text and "coffee 1" not in text

    # the first command is lost, a wrong port, a machine that says nothing, no pyserial
    used = esp32_used()
    used.asleep = 1
    assert run(used, "save", os.path.join(folder, "asleep"), *USB)[0] == 0
    assert "cannot be used" in str(run(used, "save", other + "2", "--port", "COM1")[0])
    used.asleep = 99
    assert "No answer" in str(run(used, "save", other + "2", *USB)[0])
    flash_backup.serial = None
    try:
        flash_backup.main(["save", other + "2", *USB])
        raise AssertionError("no pyserial")
    except SystemExit as stop:
        assert "pyserial" in str(stop.code)


def test_git():
    """The profiles that were removed are told by the version: here the commit of this tree, if it is one"""
    here = flash_backup.subprocess.run(["git", "rev-parse", "--short=7", "HEAD"], cwd=flash_backup.MACHINE, stdout=-1, stderr=-3).stdout.decode().strip()
    if here:
        with_flat = [{"id": name} for name in ("adaptive", "bloom", "clean", "current_auto", "descale", "manual", "time")]
        assert flash_backup.removed_from(here + " 2026-12-29 10:00", with_flat) == ["flat"]
        assert flash_backup.removed_from(here + "+dirty 2026-12-29 10:00", with_flat) is None
        assert flash_backup.removed_from("0123456789 2026-12-29 10:00", with_flat) is None


test_git()
server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
threading.Thread(target=server.serve_forever, daemon=True).start()
flash_backup.BRIDGE = flash_backup.ESP32 = "127.0.0.1:%d" % server.server_port
flash_backup.subprocess = types.SimpleNamespace(PIPE=-1, DEVNULL=-3, run=lambda *_, **__: types.SimpleNamespace(
    returncode=0, stdout="".join("docs/profiles/%s.json\n" % name for name, _, _ in FIRMWARE).encode()))
with tempfile.TemporaryDirectory() as temporary:
    flash_backup.logs = lambda: temporary
    test_r4_to_esp32(temporary, WIFI)
    test_r4_to_esp32(temporary, USB)
    test_old_backup(temporary)
    test_esp32(temporary)
    test_damaged(temporary)
    test_cut(temporary)
    code, text = run(None, "list")
    assert code == 0 and "damaged_0" in text and text.count("NOT WHOLE") >= 5, text
    os.chdir(temporary)
    assert run(esp32_used(), "save", *WIFI)[0] == 0
    assert [name for name in os.listdir(temporary) if name.startswith("backup_esp32_")], "the folder by default"
    os.chdir(os.path.dirname(os.path.abspath(__file__)))
server.shutdown()
print("ALL OK")
