"""tools/mapping/flash_backup.py with --port: a machine made here answers on a port that is not one. What the real USB does is not proven.
Run by test/run.sh; alone: python test/flash_backup_test.py"""
import contextlib
import io
import os
import sys
import tempfile
import types

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools", "mapping"))
import flash_backup

flash_backup.QUIET_S = 0.02
flash_backup.FIRST_ANSWER_S = 0.1
flash_backup.ANSWER_TIMEOUT_S = 0.3


class Machine:
    """The values of a machine with the profiles of the slots 0 and 3, and its console"""

    def __init__(self, values, opv):
        self.values, self.opv = dict(values), opv
        self.refused = set()      # the names it does not take
        self.asleep = 0           # the lines it misses at the start
        self.cut = None           # the command whose answer loses its end
        self.lines = []

    def set_lines(self, where):
        return "".join("SET %s %s 0 100\r\n" % (name, value) for (place, name), value in self.values.items() if place == where)

    def answer(self, line):
        self.lines.append(line)
        if self.asleep:
            self.asleep -= 1
            return ""
        words = line.split()
        if line in ("s", "s @0", "s @3"):
            slot = 0 if line == "s" else int(line[-1])
            text = ("PROFILE 0 Auto\r\nPROFILE 3 Flat\r\nEDIT %d\r\n" % slot + self.set_lines(slot) + "MACHINE\r\n" + self.set_lines("machine")
                    + "END\r\n")
        elif words[:1] == ["s"]:
            where = int(words.pop(1)[1:]) if words[1][0] == "@" else "machine"
            name, value = words[1:]
            if name in self.refused:
                return "ERR out of range\r\n"
            if name == "opv":
                self.opv = value
            else:
                self.values[(where, name)] = value
            return "OK %s %s\r\n" % (name, value)
        else:
            text = {"b": "PRESSURE 0.00 bar | OPV stored %s\r\n" % (self.opv + " bar" if self.opv else "none"),
                    "v": "VERSION abc\r\nUPTIME 1\r\n", "p": "PERF\r\nBOOT power-on\r\n",
                    "j": "JOURNAL\r\n#1 USER\r\nEND\r\n"}.get(line, "")
        return text[:-8] if line == self.cut else text


class Port:
    """serial.Serial, as far as the tool uses it. The answers come in small pieces, some reads give nothing."""
    machine = None

    def __init__(self):
        self.waiting, self.typed, self.reads, self.dtr, self.rts = b"", b"", 0, True, True

    def open(self):
        assert not self.dtr and not self.rts, "the ESP32 would restart"
        if self.port != "COM7":
            raise OSError("no such port")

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


def run(machine, *arguments):
    """(the error or 0, what it printed)"""
    Port.machine = machine
    flash_backup.serial = types.SimpleNamespace(Serial=Port)
    flash_backup.usb = None
    out = io.StringIO()
    try:
        with contextlib.redirect_stdout(out):
            flash_backup.main(list(arguments))
        code = 0
    except SystemExit as stop:
        code = stop.code or 0
    return code, out.getvalue()


R4 = {(0, "temp"): "93", (0, "flowstop"): "0.42", (3, "temp"): "90", (3, "loss"): "38", ("machine", "flush"): "7"}
DEFAULTS = {(0, "temp"): "92", (0, "flowstop"): "0.30", (3, "temp"): "90", (3, "loss"): "50", ("machine", "flush"): "5"}

with tempfile.TemporaryDirectory() as folder:
    backup = os.path.join(folder, "backup")

    # saved from one machine, whose first command is lost, and set in another
    r4 = Machine(R4, "10.51")
    r4.asleep = 1
    code, text = run(r4, "save", backup, "--port", "COM7")
    assert code == 0 and "6 values saved" in text, (code, text)
    assert run(r4, "save", backup, "--port", "COM7")[0] != 0   # never over a backup

    board = Machine(DEFAULTS, None)
    code, text = run(board, "restore", backup, "--port", "COM7")
    assert code == 0 and "6 values, 5 set, 0 refused, 0 different" in text, (code, text)
    assert board.values == R4 and board.opv == "10.51"
    board.lines = []
    assert run(board, "restore", backup, "--port", "COM7")[0] == 0
    assert not [line for line in board.lines if len(line.split()) > 2], "nothing is set again"

    # a value refused is said, the others are set
    board = Machine(DEFAULTS, None)
    board.refused = {"loss"}
    code, text = run(board, "restore", backup, "--port", "COM7")
    assert code == 1 and "1 refused, 1 different" in text and "DIFFERENT 3 loss: saved 38" in text, (code, text)

    # an answer cut on the way: nothing is saved, nothing is set
    for name in ("s", "s @3", "j", "b"):
        r4.cut = name
        other = os.path.join(folder, "cut")
        code, _ = run(r4, "save", other, "--port", "COM7")
        assert "STOPPED" in str(code) and not os.path.exists(other), (name, code)
    board = Machine(DEFAULTS, None)
    board.cut = "s @3"
    assert "STOPPED" in str(run(board, "restore", backup, "--port", "COM7")[0]) and board.values == DEFAULTS

    # a wrong port, a machine that says nothing, no pyserial
    assert "cannot be used" in str(run(r4, "save", folder, "--port", "COM1")[0])
    r4.asleep = 99
    assert "No answer" in str(run(r4, "save", folder, "--port", "COM7")[0])
    flash_backup.serial = None
    try:
        flash_backup.main(["save", folder, "--port", "COM7"])
        raise AssertionError("no pyserial")
    except SystemExit as stop:
        assert "pyserial" in str(stop.code)

print("ALL OK")
