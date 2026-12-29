"""tools/esp32_deploy.py against a false board on this PC: its web server (with the real curl), then its USB port and a false esptool. What the real board,
its Wi-Fi and its USB do is not proven. Run by test/run.sh; alone: python test/esp32_deploy_test.py"""
import contextlib
import hashlib
import http.server
import io
import json
import os
import re
import struct
import subprocess
import sys
import tempfile
import threading
import types
import zlib

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools"))
import esp32_deploy as tool

OLD, NEW = "aaaaaaa 2026-12-01 10:00", "bbbbbbb 2026-12-29 10:00"
PASSWORD = "se'cr\\et"
MARK = b"COFFEE_BOARD=xiao_s3\0"


def image_of(version, mark=MARK):
    return b"\xe9" + b"." * 5000 + mark + b"COFFEE_VERSION=" + version.encode() + b"\0" + b"." * 5000


class Board:
    """The web server of the machine (link/WebXiao.cpp): Digest with a number good for one request, and the rules of /update"""

    def __init__(self, version=OLD):
        self.version, self.password = version, PASSWORD
        self.usb = "none, the machine is this board"
        self.in_use = False            # 409
        self.never_rests = False       # the image is kept, the restart does not come
        self.refuses_image = False     # the old one starts again
        self.dies = False              # nothing after the update
        self.cut = None                # "before" or "after" the image is kept: no answer
        self.waiting = None
        self.silent = 0                # /state without an answer, as many times
        self.received, self.nonces, self.asked = [], set(), 0
        self.wasted = 0                # bytes of the bodies refused by a 401

    def state(self):
        if self.silent:
            self.silent -= 1
            return None
        answer = {"r4": True, "usb": self.usb, "updating": self.waiting is not None, "bridgeVersion": self.version, "r4Version": self.version}
        if "this board" in self.usb:
            answer["machineOff"] = False
        if self.waiting and not self.never_rests:   # it restarts after this answer
            if not self.refuses_image:
                self.version = self.waiting
            self.waiting, self.silent = None, 99999 if self.dies else 2
        return json.dumps(answer, separators=(",", ":"))   # (as the board: check.sh reads it with sed)

    def proven(self, header, method, path):
        part = dict((name, quoted or plain) for name, quoted, plain in re.findall(r'(\w+)=(?:"([^"]*)"|([^\s,]+))', header or ""))
        if not (header or "").startswith("Digest") or part.get("nonce") not in self.nonces:
            return False
        self.nonces.clear()

        def md5(text):
            return hashlib.md5(text.encode()).hexdigest()
        return part["response"] == md5(":".join([md5("admin:coffee:" + self.password), part["nonce"], part["nc"], part["cnonce"], part["qop"],
                                                 md5(method + ":" + path)]))

    def update(self, body):
        """(status, text), None: the connection is cut"""
        image = body.split(b"\r\n\r\n", 1)[1].rsplit(b"\r\n--", 1)[0]
        self.received.append(image)
        if self.cut == "before":
            return None
        if self.in_use:
            return 409, "Refused: the machine is in use, send it again when it is at rest.\n"
        if MARK not in image:
            return 400, "Refused: not the firmware of this machine.\n"
        self.waiting = re.search(rb"COFFEE_VERSION=([^\0]+)\0", image).group(1).decode()
        return None if self.cut == "after" else (202, "STARTED: %s is received\n" % self.waiting)


class Handler(http.server.BaseHTTPRequestHandler):
    board = None

    def log_message(self, *_):
        pass

    def say(self, status, text, headers=()):
        self.send_response(status)
        for name, value in headers:
            self.send_header(name, value)
        self.send_header("Content-Length", str(len(text)))
        self.end_headers()
        self.wfile.write(text.encode())

    def do_GET(self):
        text = self.board.state()
        if text is None:
            self.close_connection = True
        else:
            self.say(200, text)

    def do_POST(self):
        board = self.board
        body = self.rfile.read(int(self.headers.get("Content-Length", 0)))
        if not board.proven(self.headers.get("Authorization"), "POST", self.path):
            board.asked += 1
            board.wasted += len(body)
            nonce = "%032x" % board.asked
            board.nonces = {nonce}
            self.say(401, "", [("WWW-Authenticate", 'Digest realm="coffee", qop="auth", nonce="%s", opaque="00"' % nonce)])
            return
        answer = board.update(body)
        if answer is None:
            self.close_connection = True
        else:
            self.say(*answer)


def run(*arguments):
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        code = tool.main(list(arguments))
    text = out.getvalue()
    assert text.count("\n") >= 1 and text.split()[0] == {0: "ok", 1: "FAIL", 2: "WAIT"}[code], (code, text)
    assert PASSWORD not in text
    return code, text


def write(folder, name, data):
    path = os.path.join(folder, name)
    with open(path, "wb") as file:
        file.write(data)
    return path


# ---------------------------------------------------------------- By the Wi-Fi

def test_wifi(folder):
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    host = "127.0.0.1:%d" % server.server_port
    commands = []
    really = tool.subprocess.run

    def watched(command, **options):
        commands.append(command)
        return really(command, **options)
    tool.subprocess = types.SimpleNamespace(run=watched, PIPE=-1, STDOUT=-2, DEVNULL=-3)
    tool.POLL_S, tool.UPDATE_S = 0.02, 1

    def update(*more, version=OLD, **settings):
        Handler.board = board = Board(version)
        for name, value in settings.items():
            assert hasattr(board, name)
            setattr(board, name, value)
        return (board,) + run("wifi", host, *more)

    board, code, text = update()
    assert code == 0 and "updated (%s -> %s)" % (OLD, NEW) in text and board.version == NEW, text
    assert board.received == [image_of(NEW)] and board.asked == 1 and board.wasted == 0, "the image travels once"
    assert commands and not any(PASSWORD in word for command in commands for word in command), "the password is in the arguments"

    # the same version: nothing is sent, unless forced
    board, code, text = update(version=NEW)
    assert code == 0 and "already runs" in text and not board.received
    board, code, text = update("force", version=NEW)
    assert code == 0 and board.received and "does not prove" in text

    # not the machine, or a board that does not say what it is: nothing is sent, even forced
    for settings in ({"usb": "connected"}, {"usb": "0000:0000 connected"}, {"silent": 99}):
        for more in ((), ("force",)):
            board, code, text = update(*more, **settings)
            assert code == 1 and "nothing was sent" in text and not board.received, (settings, text)
    board, code, text = update(silent=2)
    assert code == 0, "one answer lost is not a board that is away"

    board, code, text = update(password="another")
    assert code == 1 and "password is refused" in text and not board.received

    # in use: before, or once the image is received; and one already waits
    board, code, text = update(in_use=True)
    assert code == 2 and "in use" in text and board.version == OLD
    board, code, text = update(never_rests=True)
    assert code == 2 and "is received" in text and board.version == OLD
    board, code, text = update(waiting=OLD, never_rests=True)
    assert code == 2 and not board.received

    # cut, without the image or with it
    board, code, text = update(cut="before")
    assert code == 1 and "cut" in text and board.version == OLD
    board, code, text = update(cut="after")
    assert code == 0 and board.version == NEW

    # it restarts with the old one, or not at all
    board, code, text = update(refuses_image=True)
    assert code == 1 and "runs '%s', not '%s'" % (OLD, NEW) in text
    board, code, text = update(dies=True)
    assert code == 1 and "has not answered since" in text

    # the crash test is on the board: another version, so it is taken off without a word more. It is never what the usual words send
    board, code, text = update(version=NEW + tool.CRASH_MARK)
    assert code == 0 and board.version == NEW
    write(folder, "firmware.bin", image_of(NEW + tool.CRASH_MARK))
    board, code, text = update()
    assert code == 1 and "crash test" in text and not board.received, text

    # what was built is not the machine
    write(folder, "firmware.bin", image_of(NEW, b"bridgeVersion"))
    board, code, text = update()
    assert code == 1 and not board.received
    write(folder, "firmware.bin", image_of(NEW))
    server.shutdown()


# ---------------------------------------------------------------- By the USB

def table(*rows):
    data = b"".join(struct.pack("<HBBII16sI", 0x50AA, kind, subtype, offset, size, name.encode(), 0) for name, kind, subtype, offset, size in rows)
    return data + b"\xeb\xeb" + b"\xff" * (0xC00 - len(data) - 2)


def rows_of_csv():
    """partitions_xiao_s3.csv, the real one: what is checked is this map"""
    kinds = {"nvs": 2, "ota": 0, "ota_0": 0x10, "ota_1": 0x11, "spiffs": 0x82, "coredump": 3}
    with open(os.path.join(tool.MACHINE, "partitions_xiao_s3.csv"), encoding="utf-8") as file:
        cells = [[cell.strip() for cell in line.split(",")] for line in file if line.strip() and line[0] != "#"]
    return [(name, 1 if kind == "data" else 0, kinds[subtype], int(offset, 16), int(size, 16)) for name, kind, subtype, offset, size in cells]


OURS = rows_of_csv()
BRIDGE = [("nvs", 1, 2, 0x9000, 0x5000), ("otadata", 1, 0, 0xE000, 0x2000), ("app0", 0, 0x10, 0x10000, 0x640000), ("app1", 0, 0x11, 0x650000, 0x640000),
          ("spiffs", 1, 0x82, 0xC90000, 0x360000), ("coredump", 1, 3, 0xFF0000, 0x10000)]   # default_16MB.csv of the Arduino core


class Flash:
    """A board on a USB port: its flash, that a false esptool reads and writes by whole sectors, and its console"""

    def __init__(self, rows=(), app=b""):
        self.memory = bytearray(b"\xff" * 0x1000000)
        if rows:
            self.memory[0x8000:0x8C00] = table(*rows)
            for name, kind, _, offset, size in rows:
                if kind == 1:
                    self.memory[offset:offset + size] = (name.encode() * size)[:size]
        self.memory[0x10000:0x10000 + len(app)] = app
        self.writes, self.starts, self.running, self.fails, self.mute, self.erased, self.lies = 0, 0, False, None, False, 0, False
        self.chip = "f4:12:fa:00:00:01"
        self.takes_usb = self.gone = False   # the bridge: once it runs, its USB is the one of the R4 and the port is gone
        self.pieces = None                   # the USB unplugged after as many pieces

    def esptool(self, command, **_):
        done = self.does(command)
        self.gone = self.gone or self.takes_usb and command[command.index("--after") + 1] != "no_reset" and tool.runs_bridge(lambda address, size: self.memory[address:address + size])
        return done

    def does(self, command):
        assert command[:len(tool.ESPTOOL)] == tool.ESPTOOL and command[command.index("--chip") + 1] == "esp32s3"
        self.running = False
        if self.gone:
            return types.SimpleNamespace(returncode=2, stdout=b"A fatal error occurred: could not open the port\n")
        if "read_mac" in command:
            return types.SimpleNamespace(returncode=0, stdout=b"Chip is ESP32-S3\r\nMAC: %s\r\nStub is running...\r\nMAC: %s\r\n" % ((self.chip.encode(),) * 2))
        for name in ("read_flash", "write_flash", "verify_flash", "erase_flash"):
            if self.fails == name and name in command:
                return types.SimpleNamespace(returncode=2, stdout=b"Connecting...\nA fatal error occurred: could not open\n")
        if "erase_flash" in command:
            self.erased += 1
            self.writes += 1
            self.memory[:] = b"\xff" * len(self.memory)
        elif "verify_flash" in command:
            address, path = command[-2:]
            with open(path, "rb") as file:
                data = file.read()
            if self.lies or self.memory[int(address, 16):int(address, 16) + len(data)] != data:
                return types.SimpleNamespace(returncode=2, stdout=b"-- verify FAILED (digest mismatch)\n")
        elif "read_flash" in command:
            address, size, path = command[command.index("read_flash") + 1:]
            with open(path, "wb") as file:
                file.write(self.memory[int(address, 16):int(address, 16) + int(size, 16)])
        else:
            self.writes += 1
            pieces = command[command.index("--flash_size") + 2:]
            for number, (address, path) in enumerate(zip(pieces[::2], pieces[1::2])):
                if number == self.pieces:
                    return types.SimpleNamespace(returncode=2, stdout=b"A fatal error occurred: the port was lost\n")
                with open(path, "rb") as file:
                    data = file.read()
                address = int(address, 16)
                end = (address + len(data) + 0xFFF) // 0x1000 * 0x1000
                self.memory[address:end] = data + b"\xff" * (end - address - len(data))
        return types.SimpleNamespace(returncode=0, stdout=b"")


class Port:
    boards = {}      # by port

    def __init__(self):
        self.dtr = self._rts = True
        self.waiting, self.opened = b"", False

    @property
    def rts(self):
        return self._rts

    @rts.setter
    def rts(self, value):
        if self.opened and self._rts and not value:   # the pulse that starts the program
            board = self.boards[self.port]
            board.running, board.starts = True, board.starts + 1
        self._rts = value

    def open(self):
        assert not self.dtr and not self._rts
        self.opened = True

    def close(self):
        self.opened = False

    def reset_input_buffer(self):
        self.waiting = b""

    def write(self, data):
        board = self.boards[self.port]
        if data == b"v\n" and board.running and not board.mute:
            runs = re.search(rb"COFFEE_VERSION=([^\0]+)\0", bytes(board.memory[0x10000:0x20000]))
            self.waiting = b"VERSION " + runs.group(1) + b"\r\nUPTIME 1\r\n"

    def read(self, _):
        piece, self.waiting = self.waiting, b""
        return piece


def test_conversion(folder, flash, refused, bridge):
    """The bridge becomes the machine, and the way back. The bridge as it is on its board: updated by the Wi-Fi, it runs from the second place"""
    def bridge_board(number=2):
        board = Flash(BRIDGE, b"\xe9 the demo")
        board.takes_usb = True
        board.memory[0x650000:0x650000 + len(bridge)] = bridge
        for place, value in ((0xE000, 1), (0xF000, number)):
            board.memory[place:place + 32] = struct.pack("<I24xI", value, zlib.crc32(struct.pack("<I", value), 0xFFFFFFFF))
        return board

    copies = os.path.join(folder, "logs", "private")
    tool.private_folder = lambda: copies
    before = bytes(bridge_board().memory)

    def files():
        return sorted(os.listdir(copies)) if os.path.isdir(copies) else []

    # no copy: nothing is written. Nor with one of another chip, of a board that does not start the bridge, or damaged
    refused("no good copy of the bridge", {"COM8": bridge_board()}, "COM8", "convert")
    refused("name the port", {"COM8": bridge_board()}, "convert")
    refused("the machine already", {"COM8": Flash(OURS)}, "COM8", "convert")
    # (what Windows says of the port proves nothing: the same number, another chip)
    other = bridge_board()
    other.chip = "f4:12:fa:00:00:02"
    code, text = flash({"COM8": other}, "save", "COM8")
    assert code == 0, text
    refused("no good copy of the bridge", {"COM8": bridge_board()}, "COM8", "convert")
    code, text = flash({"COM8": bridge_board(number=3)}, "save", "COM8")   # (3: the first place again)
    assert code == 0 and "does NOT start the bridge" in text, text
    refused("no good copy of the bridge", {"COM8": bridge_board()}, "COM8", "convert")
    for name in files():
        os.remove(os.path.join(copies, name))

    refused_app = bridge_board()   # its program was refused by the bootloader, the other place starts
    refused_app.memory[0xF018:0xF01C] = struct.pack("<I", 4)
    assert not tool.runs_bridge(lambda address, size: refused_app.memory[address:address + size])

    # a copy that cannot be trusted is not kept
    board = bridge_board()
    board.lies = True
    refused("not the same as the board", {"COM8": board}, "save", "COM8")
    board = bridge_board()
    board.fails = "read_flash"
    refused("esptool failed", {"COM8": board}, "save", "COM8")
    assert files() == []

    # git would take it, or cannot tell: not even read
    write(folder, ".git", b"no link")
    refused("git does not ignore", {"COM8": bridge_board()}, "save", "COM8")
    os.remove(os.path.join(folder, ".git"))
    subprocess.run(["git", "init", "-q", folder], check=True, timeout=20)
    refused("git does not ignore", {"COM8": bridge_board()}, "save", "COM8")
    write(folder, ".gitignore", b"/logs/private/\n")
    board = bridge_board()
    code, text = flash({"COM8": board}, "save", "COM8")
    assert code == 0 and "It starts the bridge" in text and "password" in text and board.writes == 0, text
    copy = os.path.join(copies, next(name for name in files() if name.endswith(".bin")))
    with open(copy, "rb") as file:
        assert file.read() == before

    # the board is taken: nothing of the bridge is left, and the usual words find the machine
    code, text = flash({"COM8": board}, "COM8", "convert")
    assert code == 0 and board.erased == 1 and copy in text and "it runs " + NEW in text, text
    assert b"bridgeVersion" not in board.memory and board.memory[0xC90000:0xFF0000] == b"\xff" * 0x360000 and board.memory[0x9000:0xE000] == b"\xff" * 0x5000
    code, text = flash({"COM8": board})
    assert code == 0 and "not touched" in text, text
    refused("the machine already", {"COM8": Flash(OURS)}, "COM8", "convert", "force")

    # the program that tests the boards went first: the copy made before it is still good, and nothing of it has to be left
    tested = bridge_board()
    tested.memory[0x8000:0x8C00], tested.memory[0xF000:0xF020] = table(*BRIDGE), b"\xff" * 32
    refused("is the BRIDGE", {"COM8": tested}, "COM8")
    code, text = flash({"COM8": tested}, "COM8", "convert")
    assert code == 0 and copy in text, text

    # erased, then the write fails: said, and the usual words end the work
    cut = bridge_board()
    cut.fails = "write_flash"
    code, text = flash({"COM8": cut}, "COM8", "convert")
    assert code == 1 and "The chip is erased" in text and cut.erased == 1, text
    cut.fails = None
    assert flash({"COM8": cut}, "COM8")[0] == 0

    # the USB unplugged during the erasing: the bridge may still be seen, the same line ends the work
    for left in (0x9000, 0x700000):
        cut = bridge_board()
        cut.memory[:left] = b"\xff" * left
        cut.fails = "erase_flash"
        code, text = flash({"COM8": cut}, "COM8", "convert")
        assert code == 1 and "partly erased" in text and "with convert" in text, text
        cut.fails = None
        assert flash({"COM8": cut}, "COM8", "convert")[0] == 0

    # and after each piece of the writing: the usual words end it, whatever is there
    for pieces in range(4):
        cut = bridge_board()
        cut.pieces = pieces
        code, text = flash({"COM8": cut}, "COM8", "convert")
        assert code == 1 and "The chip is erased" in text, text
        cut.pieces = None
        code, text = flash({"COM8": cut}, "COM8")
        assert code == 0 and "it runs " + NEW in text, text

    # the way back: the same bytes; not a damaged copy, nor the one of another chip
    other = Flash(OURS)
    other.chip = "f4:12:fa:00:00:02"
    refused("copy of the chip", {"COM8": other}, "putback", "COM8", copy)
    refused("not a copy", {"COM8": Flash(OURS)}, "putback", "COM8", copy[:-4] + ".json")
    code, text = flash({"COM8": board}, "putback", "COM8", copy)
    assert code == 0 and "the bridge" in text and board.memory == before, text
    with open(copy, "r+b") as file:
        file.seek(0x700000)
        file.write(b"?")
    refused("not whole", {"COM8": Flash(OURS)}, "putback", "COM8", copy)
    refused("no good copy", {"COM8": bridge_board()}, "COM8", "convert")
    # the other board that is the bridge (the NANO), or this one before its copy: not even with force
    refused("Is it the right board", {"COM8": bridge_board()}, "COM8", "convert", "force")
    tested = bridge_board()
    tested.memory[0xF000:0xF020] = b"\xff" * 32
    code, text = flash({"COM8": tested}, "COM8", "convert", "force")   # no copy can be made any more
    assert code == 0 and "to build it again" in text, text


def test_usb(folder):
    sys.path.insert(0, os.path.join(tool.MACHINE, "tools", "mapping"))
    import flash_backup
    flash_backup.QUIET_S, flash_backup.FIRST_ANSWER_S = 0.01, 0.05
    tool.USB_START_S = 1
    tool.time = types.SimpleNamespace(monotonic=tool.time.monotonic, strftime=tool.time.strftime, sleep=lambda _: None)
    write(folder, "partitions.bin", table(*OURS))
    write(folder, "bootloader.bin", b"\xe9boot" * 3000)
    tool.BOOT_APP0 = write(folder, "boot_app0.bin", b"\x01" * 0x2000)

    def flash(boards, *arguments, others=()):
        Port.boards = boards
        ports = [types.SimpleNamespace(device=name, vid=0x303A, serial_number="chip " + name, description="USB") for name in boards]
        ports += [types.SimpleNamespace(device=name, vid=0x2341, serial_number="R4", description="Nano R4") for name in others]
        tool.serial = types.SimpleNamespace(Serial=Port, tools=types.SimpleNamespace(list_ports=types.SimpleNamespace(comports=lambda: ports)))
        really = subprocess.run
        tool.subprocess = types.SimpleNamespace(run=lambda command, **options: really(command, timeout=20, **options) if command[0] == "git" else
                                                boards[command[command.index("--port") + 1]].esptool(command), PIPE=-1, STDOUT=-2)
        return run(*(arguments if arguments[:1] in (("save",), ("putback",)) else ("usb",) + arguments))

    def kept(board, before, rows):
        for name, kind, subtype, offset, size in rows:
            if kind == 1 and subtype not in (0, 3) and board.memory[offset:offset + size] != before[offset:offset + size]:
                return False
        return True

    # a new board, then the machine updated: its data are the same bytes
    board = Flash()
    code, text = flash({"COM7": board}, others=["COM3"])
    assert code == 0 and "it runs " + NEW in text and "no data" in text and board.starts == 1, text
    board = Flash(OURS, image_of(OLD))
    before = bytes(board.memory)
    code, text = flash({"COM7": board})
    assert code == 0 and "not touched" in text and "machine 0x610000-0x620000" in text and kept(board, before, OURS), text
    assert board.memory[0x10000:0x10000 + len(image_of(NEW))] == image_of(NEW) and board.memory[0xE000:0x10000] == b"\x01" * 0x2000

    def refused(words, boards, *arguments, **options):
        code, text = flash(boards, *arguments, **options)
        assert code == 1 and words in text, text
        assert not any(board.writes for board in boards.values()), "something was written"

    # which board: several, none, not an ESP32, the bridge, another program
    refused("several ESP32", {"COM7": Flash(OURS), "COM8": Flash(BRIDGE)})
    refused("several ESP32", {"COM7": Flash(OURS), "COM8": Flash(BRIDGE)}, "force")
    refused("no ESP32", {}, others=["COM3"])
    refused("not the port of an ESP32", {"COM7": Flash(OURS)}, "COM3", others=["COM3"])
    refused("not the port of an ESP32", {"COM7": Flash(OURS)}, "COM9")
    bridge = b"\xe9" + b"." * 6000 + b'"bridgeVersion":"%s"'
    refused("is the BRIDGE", {"COM8": Flash(BRIDGE, bridge)})
    refused("is the BRIDGE", {"COM8": Flash(BRIDGE, bridge)}, "force")   # (the port is not named)
    refused("is the BRIDGE", {"COM8": Flash(BRIDGE, bridge)}, "COM8")
    refused("is the BRIDGE", {"COM8": Flash(BRIDGE, bridge)}, "COM8", "force")   # (convert is its word)
    updated = Flash(BRIDGE, b"demo")   # updated by the Wi-Fi, the bridge runs from the second place: the first one keeps something older
    updated.memory[0x650000:0x650000 + len(bridge)] = bridge
    refused("is the BRIDGE", {"COM8": updated}, "COM8")
    refused("another program", {"COM7": Flash(BRIDGE, b"demo")})
    assert flash({"COM7": Flash(BRIDGE, b"demo")}, "com7")[0] == 0
    two = {"COM7": Flash(OURS), "COM8": Flash(BRIDGE, bridge)}
    assert flash(two, "COM7")[0] == 0 and two["COM7"].writes == 1 and two["COM8"].writes == 0

    test_conversion(folder, flash, refused, bridge)

    # the crash test: its own build, said in the line; the usual words take it off
    os.mkdir(tool.CRASH_BUILD)
    for name in ("partitions.bin", "bootloader.bin"):
        with open(os.path.join(folder, name), "rb") as file:
            write(tool.CRASH_BUILD, name, file.read())
    refused("not built", {"COM7": Flash(OURS)}, "COM7", "crash")
    write(tool.CRASH_BUILD, "firmware.bin", image_of(NEW))
    refused("not the build of the crash test", {"COM7": Flash(OURS)}, "COM7", "crash")
    write(tool.CRASH_BUILD, "firmware.bin", image_of(NEW + tool.CRASH_MARK))
    refused("name the port", {"COM7": Flash(OURS)}, "crash")
    refused("is the BRIDGE", {"COM7": Flash(BRIDGE, bridge)}, "COM7", "crash")
    board = Flash(OURS, image_of(NEW))
    before = bytes(board.memory)
    code, text = flash({"COM7": board}, "COM7", "crash")
    assert code == 0 and "THE CRASH TEST" in text and NEW + tool.CRASH_MARK in text and kept(board, before, OURS), text
    code, text = flash({"COM7": board}, "COM7")
    assert code == 0 and "CRASH" not in text and kept(board, before, OURS), text

    # the layout changes
    moved = [(name, kind, subtype, offset, 0x340000 if name == "spiffs" else size) for name, kind, subtype, offset, size in OURS]
    refused("layout", {"COM7": Flash(moved)})
    refused("layout", {"COM7": Flash(moved)}, "COM7")
    code, text = flash({"COM7": Flash(moved)}, "COM7", "force")
    assert code == 0 and "are lost: spiffs" in text

    # a piece that would reach the data, whatever the reason
    write(folder, "bootloader.bin", b"\xe9" * 0x8001)
    refused("does not fit", {"COM7": Flash(OURS)})
    write(folder, "bootloader.bin", b"\xe9boot")
    over = [(name, kind, subtype, 0x9000, 0x6000) if name == "nvs" else (name, kind, subtype, offset, size) for name, kind, subtype, offset, size in OURS]
    write(folder, "partitions.bin", table(*over))
    refused("would erase nvs", {"COM7": Flash()})
    write(folder, "partitions.bin", table(*OURS))
    with open(os.path.join(folder, "firmware.bin"), "ab") as file:
        file.write(b"." * 0x640000)
    refused("does not fit", {"COM7": Flash(OURS)})
    write(folder, "firmware.bin", image_of(NEW))

    # esptool fails, the board says nothing afterwards, no pyserial
    board = Flash(OURS)
    board.fails = "read_flash"
    refused("esptool failed", {"COM7": board})
    board.fails = "write_flash"
    assert "esptool failed" in flash({"COM7": board})[1]
    board.fails, board.mute = None, True
    code, text = flash({"COM7": board})
    assert code == 1 and "does not say its version" in text
    tool.serial = None
    assert "pyserial" in run("usb")[1]


with tempfile.TemporaryDirectory() as build:
    tool.BUILD, tool.CRASH_BUILD = build, os.path.join(build, "crash")
    tool.SECRETS = write(build, "wifi_secrets.h", b'#define WIFI_SSID "x"\n#define OTA_PASSWORD  "' + PASSWORD.encode() + b'"\n')
    write(build, "firmware.bin", image_of(NEW))
    test_wifi(build)
    test_usb(build)
print("ALL OK")
