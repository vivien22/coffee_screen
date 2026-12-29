#!/usr/bin/env python3
"""Puts the firmware of the machine built for the ESP32 (env xiao_s3) on its board. tools/check.sh runs it, after its checks:

    sh tools/check.sh deploy esp32 [force]               by the Wi-Fi
    sh tools/check.sh deploy esp32 usb [COM7] [force]    by the USB: the first time, or when the board no longer joins the network

    sh tools/check.sh deploy esp32 usb COM7 convert [force]   the board of the BRIDGE becomes the machine, once
    sh tools/check.sh deploy esp32 usb COM7 crash        the trial build that crashes on demand (env xiao_s3_crash), on the bench; the same without crash takes it off

    python tools/esp32_deploy.py wifi <name or address> [force]
    python tools/esp32_deploy.py usb [COM7] [force | convert | crash]      (with the python of PlatformIO: pyserial)
    python tools/esp32_deploy.py save COM7               a copy of the WHOLE flash of a board on the PC, compared with the board; it writes nothing on it
    python tools/esp32_deploy.py putback COM7 <copy.bin> [force]           that copy, back on the board: the way back to the bridge

One line says what came of it. Exit status: 0 done, or already up to date; 1 failed; 2 put off, the machine is in use.

By the Wi-Fi: POST /update (HTTP Digest, the password of bridge/src/bridge/wifi_secrets.h, given to curl on its standard input: neither in its
arguments nor in what is printed). Nothing is sent to a board that does not say it is the machine: the bridge is the same board.
force: also when the board runs that version already.

By the USB: esptool writes the bootloader, the table of the partitions, the choice of the application and the application, each sector by sector:
nothing else is erased. The table of the board is read first, and nothing is written if one of these pieces touched the data (settings, what was learned,
profiles, journal) or if their place changed. This tool never erases the whole flash.
force, with the port named: also when the layout changes (the data are lost). Never on the bridge: a board that holds its program, even in the place it does not run
from, is only written by the word convert.

convert: the ESP32 of the bridge is the one that becomes the machine. It ERASES the whole chip: the bridge leaves its program in the second place, its table, its
Wi-Fi settings, and its files where the new table puts others. So it wants a good copy of the bridge first (save), of that very chip; force: without it, for a bridge that was
already written over (by the program that tests the boards), refused while the board still starts the bridge: the old board of the bridge (the ESP32-S3 NANO) looks the
same on the USB, only the number of the chip tells them apart. Nothing to say afterwards: the usual commands find the machine.
The copies hold the password of the Wi-Fi and the keys of the scale: they go to logs/private, that git ignores, and nowhere git would take them.
Tests: test/esp32_deploy_test.py.
"""
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import time
import zlib

try:
    import serial   # pyserial, for the USB only
    import serial.tools.list_ports
except ImportError:
    serial = None

MACHINE = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
BUILD = os.path.join(MACHINE, ".pio", "build", "xiao_s3")
CRASH_BUILD = BUILD + "_crash"
CRASH_MARK = " CRASH-TEST"   # the end of its version (src/Version.h)
SECRETS = os.path.join(MACHINE, "..", "bridge", "src", "bridge", "wifi_secrets.h")
CORE = os.environ.get("PLATFORMIO_CORE_DIR") or os.path.join(os.path.expanduser("~"), ".platformio")
ESPTOOL = [sys.executable, os.path.join(CORE, "packages", "tool-esptoolpy", "esptool.py")]
BOOT_APP0 = os.path.join(CORE, "packages", "framework-arduinoespressif32", "tools", "partitions", "boot_app0.bin")

UPDATE_S = 120         # how long to wait for the new version once it is sent
POLL_S = 2
SEND_S = 300
USB_START_S = 60       # the first start formats the file system
BOARD = b"COFFEE_BOARD=xiao_s3\0"
USB_VENDORS = (0x303A, 0x2886)   # Espressif (the USB of the chip itself), Seeed
SECTOR = 0x1000
TABLE_AT, TABLE_SIZE = 0x8000, 0xC00
FLASH_SIZE = 0x1000000
KEEP = ["--flash_mode", "keep", "--flash_freq", "keep", "--flash_size", "keep"]   # the bytes of the copy as they are


sys.path.insert(0, os.path.join(MACHINE, "tools", "mapping"))
import flash_backup   # noqa: E402  (the console by the USB, and who a board is)
from flash_backup import is_machine, state_of   # noqa: E402


class Refused(Exception):
    """Why nothing more is done; the board runs what it ran, unless the text says otherwise"""


class PutOff(Exception):
    """The machine is in use: later"""


def read(path):
    try:
        with open(path, "rb") as file:
            return file.read()
    except OSError as error:
        raise Refused("not built, or not found: %s" % error)


def built(crash=False):
    """The image and its version, read in the image itself: what is sent is what is announced"""
    image = read(os.path.join(CRASH_BUILD if crash else BUILD, "firmware.bin"))
    version = re.search(rb"COFFEE_VERSION=([\w .:+-]+)\0", image)
    if image[:1] != b"\xe9" or BOARD not in image or not version:
        raise Refused("firmware.bin is not the machine for the ESP32")
    version = version.group(1).decode()
    if version.endswith(CRASH_MARK) != crash:
        raise Refused("firmware.bin is%s the build of the crash test" % (" not" if crash else ""))
    return image, version


# ---------------------------------------------------------------- By the Wi-Fi

def password():
    try:
        with open(SECRETS, encoding="utf-8") as file:
            found = re.search(r'^\s*#define\s+OTA_PASSWORD\s+"([^"]*)"', file.read(), re.M)
    except OSError:
        found = None
    if not found:
        raise Refused("no OTA_PASSWORD in bridge/src/bridge/wifi_secrets.h")
    return found.group(1)


def send(host):
    """(HTTP status, answer); the status 0: no answer. curl, as for the bridge: its Digest is the one that was tried on a board. --digest: asked first with
    an empty body, the image travels once"""
    config = 'user = "admin:%s"\n' % password().replace("\\", "\\\\").replace('"', '\\"')
    try:
        done = subprocess.run([shutil.which("curl") or "curl", "-s", "-m", str(SEND_S), "--digest", "-K", "-", "-F", "firmware=@firmware.bin", "-w", "\n%{http_code}",
                               "http://%s/update" % host], cwd=BUILD, input=config.encode(), stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    except OSError as error:
        raise Refused("curl cannot be run: %s" % error)
    answer, _, status = done.stdout.decode("utf-8", "replace").rpartition("\n")
    if done.returncode != 0:   # (curl still gives the status of the first request, the 401)
        status = 0
    return int(status or 0), (answer.strip().splitlines() or [""])[0]


def wifi(host, force):
    _, version = built()
    state = None
    for _ in range(3):
        state = state or state_of(host)
    if state is None:
        raise Refused("no answer from %s: nothing was sent (another address: ESP32=192.168.1.x; the first time: deploy esp32 usb)" % host)
    if not is_machine(state):
        raise Refused("%s is not the machine on its ESP32 (the bridge?): nothing was sent" % host)

    running = state.get("r4Version")
    if running == version and not force and "+dirty" not in version:
        return "already runs %s (not updated)" % version
    if state.get("updating"):
        raise PutOff("a firmware received before waits for the machine to be at rest: nothing was sent, run this again later")

    status, answer = send(host)
    if status == 409:
        raise PutOff("not updated, the machine is in use: nothing is kept, run this again when it is at rest (%s)" % answer)
    if status == 401:
        raise Refused("the password is refused: OTA_PASSWORD of wifi_secrets.h is not the one of the firmware that runs")
    if status == 0:   # the answer may be what was lost
        state = state_of(host)
        if not state or not state.get("updating"):
            raise Refused("the upload was cut: %s should still run, run this again" % running)
    elif status != 202 or not answer.startswith("STARTED"):
        raise Refused("the machine did not take the firmware (%d): %s" % (status, answer))

    end = time.monotonic() + UPDATE_S
    while True:
        state = state_of(host)
        # it says "updating" from the moment the image is whole until it restarts: the first answer without it is the one of a new start
        if state and not state.get("updating"):
            now = state.get("r4Version")
            if now != version:
                raise Refused("it restarted but runs '%s', not '%s': the new image was refused (see /log)" % (now, version))
            proof = " (the same version as before: this does not prove which image runs)" if now == running else ""
            return "updated (%s -> %s)%s" % (running, version, proof)
        if time.monotonic() >= end:
            break
        time.sleep(POLL_S)
    if state:
        raise PutOff("%s is received, but the machine is in use: it restarts with it by itself at rest (switched off before that, it keeps the old one). "
                     "Check with: sh tools/check.sh versions" % version)
    raise Refused("%s was sent, but the machine has not answered since: look at its screen; the USB writes it again (deploy esp32 usb)" % version)


# ---------------------------------------------------------------- By the USB

def parse_table(data):
    """[(name, type, subtype, offset, size)] of a table of partitions"""
    rows = []
    for at in range(0, len(data) - 31, 32):
        magic, kind, subtype, offset, size, name = struct.unpack("<HBBII16s", data[at:at + 28])
        if magic != 0x50AA:
            break
        rows.append((name.split(b"\0")[0].decode("ascii", "replace"), kind, subtype, offset, size))
    return rows


def data_zones(rows):
    """What must outlive an update: every data partition but the choice of the application and the place of a crash"""
    return {row[0]: row for row in rows if row[1] == 1 and row[2] not in (0x00, 0x03)}


def shown(rows):
    return ", ".join("%s %#x-%#x" % (name, offset, offset + size) for name, _, _, offset, size in rows)


def plan(new_rows, board_rows, bootloader, table, choice, image):
    """[(address, name of the piece, bytes)], checked against the zones of the new table and of the board"""
    def only(kind, subtype):
        found = [row for row in new_rows if row[1:3] == (kind, subtype)]
        if len(found) != 1:
            raise Refused("the table of the partitions is not the one expected")
        return found[0]
    app, ota = only(0, 0x10), only(1, 0x00)
    pieces = [(0, "bootloader", bootloader, TABLE_AT), (TABLE_AT, "partitions", table, SECTOR), (ota[3], "choice of the application", choice, ota[4]),
              (app[3], "application", image, app[4])]
    for address, name, data, room in pieces:
        end = address + (len(data) + SECTOR - 1) // SECTOR * SECTOR   # esptool erases whole sectors, those it writes
        if not data or address % SECTOR or end > address + room:
            raise Refused("the piece '%s' does not fit in its place" % name)
        for zone in list(data_zones(new_rows).values()) + list(data_zones(board_rows).values()):
            if address < zone[3] + zone[4] and end > zone[3] and end > address:
                raise Refused("the piece '%s' (%#x-%#x) would erase %s" % (name, address, end, shown([zone])))
    return [piece[:3] for piece in pieces]


def esptool(port, *arguments, after="hard_reset"):
    """What esptool said. A command that is not the last one asks for after="no_reset": the bridge, if it starts, takes the USB port for the R4 and is lost here"""
    command = ESPTOOL + ["--chip", "esp32s3", "--port", port, "--baud", "460800", "--before", "default_reset", "--after", after] + list(arguments)
    done = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    text = done.stdout.decode("utf-8", "replace")
    if done.returncode != 0:
        said = [line for line in text.splitlines() if line.strip()]
        raise Refused("esptool failed on %s: %s (port closed in the other programs? else hold BOOT, press and release RESET, release BOOT, and run "
                      "this again)" % (port, " / ".join(said[-3:])))
    return text


def chip_of(port):
    """The address burnt in the chip, asked of the chip itself: the serial number that Windows gives of a port may be empty, or the one of the socket"""
    found = re.search(r"^MAC:\s*((?:[0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2})\s*$", esptool(port, "read_mac", after="no_reset"), re.M)
    if not found:
        raise Refused("the chip on %s does not say which one it is: nothing was written" % port)
    return found.group(1).upper()


def read_flash(port, address, size, folder):
    path = os.path.join(folder, "read.bin")
    esptool(port, "read_flash", hex(address), hex(size), path, after="no_reset")
    data = read(path)
    if len(data) != size:
        raise Refused("the flash of the board could not be read whole")
    return data


def choose_port(wanted):
    """The port, as pyserial describes it"""
    if serial is None:
        raise Refused("the USB needs pyserial: run it with the python of PlatformIO, or pip install pyserial")
    ports = list(serial.tools.list_ports.comports())
    boards = [port for port in ports if port.vid in USB_VENDORS]
    listed = "\n".join("     %s  %s  (chip %s)" % (port.device, port.description, port.serial_number) for port in boards)
    if wanted:
        port = next((port for port in ports if port.device.lower() == wanted.lower()), None)
        if port not in boards:
            raise Refused("%s is not the port of an ESP32%s" % (wanted, ". Those that are:\n" + listed if boards else ", and there is none"))
        return port
    if not boards:
        raise Refused("no ESP32 on the USB ports (a cable for data? else hold BOOT, press and release RESET, release BOOT)")
    if len(boards) > 1:
        raise Refused("several ESP32 are plugged, the bridge may be one: name the port, sh tools/check.sh deploy esp32 usb COM<n>\n" + listed)
    return boards[0]


def kind_of(texts):
    return "machine" if BOARD in texts else "bridge" if b"bridgeVersion" in texts else "other"   # (the machine has that word too)


def who(table, rows, piece):
    """What the board holds: "machine", "bridge", "new" or "other". piece(address, size): bytes of its flash"""
    if not rows and not table.strip(b"\xff"):
        return "new"
    if any(row[0] == "machine" for row in rows):
        return "machine"
    # Every application: an update by the Wi-Fi goes to the other place, the first one may hold something older. The bridge wins: never written by mistake
    found = set()
    for row in rows:
        if row[1] == 0:
            found.add(kind_of(piece(row[3], min(row[4], 0x80000))))   # the texts are at the start of an image
    return next((kind for kind in ("bridge", "machine") if kind in found), "other")


def runs_bridge(piece):
    """Whether a board starts the bridge: its program may be there and another one be chosen. piece(address, size): bytes of its flash"""
    rows = parse_table(piece(TABLE_AT, TABLE_SIZE))
    apps = sorted((row for row in rows if row[1] == 0 and row[2] >= 0x10), key=lambda row: row[2])
    choice = next((row[3] for row in rows if row[1:3] == (1, 0)), None)
    if not apps or choice is None:
        return False
    newest = 1   # nothing chosen: the first place. (3 and 4: refused after a trial, the bootloader passes over it)
    for at in (choice, choice + SECTOR):
        number, state, check = struct.unpack("<I20xII", piece(at, 32))
        if number not in (0, 0xFFFFFFFF) and state not in (3, 4) and check == zlib.crc32(struct.pack("<I", number), 0xFFFFFFFF):
            newest = max(newest, number)
    app = apps[(newest - 1) % len(apps)]
    return kind_of(piece(app[3], min(app[4], 0x80000))) == "bridge"


# ---------------------------------------------------------------- The whole flash, to a file and back

def private_folder():
    return os.path.join(flash_backup.logs(), "private")


def kept_from_git(path):
    """Refused if git would take the file: it holds the password of the Wi-Fi"""
    try:
        done = subprocess.run(["git", "-C", os.path.dirname(path), "check-ignore", "-q", path], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              env=dict(os.environ, LC_ALL="C"))
    except OSError as error:
        raise Refused("git cannot be asked whether it ignores %s: %s" % (path, error))
    if done.returncode != 0 and b"not a git repository" not in done.stdout:   # (any other trouble of git proves nothing)
        raise Refused("git does not ignore %s, and the copy holds the password of the Wi-Fi: nothing was read (is /logs/private/ in .gitignore?)" % path)


def named_port(wanted, action):
    if not wanted:
        raise Refused("%s: name the port, COM<n>" % action)
    return choose_port(wanted)


def sha256_of(path):
    return hashlib.sha256(read(path)).hexdigest()


def save(wanted):
    port = named_port(wanted, "save")
    folder = private_folder()
    os.makedirs(folder, exist_ok=True)
    chip = chip_of(port.device)
    name = "flash_%s_%s.bin" % (chip.replace(":", ""), time.strftime("%Y-%m-%d_%H%M%S"))
    path = os.path.join(folder, name)
    kept_from_git(path)
    part = path + ".part"
    try:
        # the board stays in its bootloader between the two: its program would write in the flash
        esptool(port.device, "read_flash", "0x0", hex(FLASH_SIZE), part, after="no_reset")
        flash = read(part)
        if len(flash) != FLASH_SIZE:
            raise Refused("the flash of the board could not be read whole: no copy was kept")
        try:
            esptool(port.device, "verify_flash", *KEEP, "0x0", part, after="no_reset")
        except Refused as why:
            raise Refused("the copy is not the same as the board, it was not kept: %s" % why)
        bridge = runs_bridge(lambda address, size: flash[address:address + size])
        os.rename(part, path)
    finally:
        if os.path.exists(part):
            os.remove(part)
    with open(path[:-4] + ".json", "w", encoding="utf-8") as file:
        json.dump({"chip": chip, "sha256": hashlib.sha256(flash).hexdigest(), "date": time.strftime("%Y-%m-%d %H:%M"), "bridge": bridge}, file)
    return "copied whole and compared with the board: %s. %s. It holds the password of the Wi-Fi: keep it out of git and of any share. Press RESET to start the board" % (
        path, "It starts the bridge" if bridge else "WARNING, it does NOT start the bridge: it is no way back to it")


def told(path):
    """What was written beside a copy, checked against it"""
    try:
        with open(path[:-4] + ".json", encoding="utf-8") as file:
            facts = json.load(file)
        good = os.path.getsize(path) == FLASH_SIZE and facts["sha256"] == sha256_of(path)
        return facts if good and {"chip", "bridge", "date"} <= set(facts) else None
    except (OSError, ValueError, KeyError, TypeError):
        return None


def copy_of_bridge(chip):
    """The newest good copy that starts the bridge, of that chip; None"""
    folder = private_folder()
    for name in sorted(os.listdir(folder) if os.path.isdir(folder) else [], key=lambda name: name[-21:], reverse=True):
        path = os.path.join(folder, name)
        facts = told(path) if name.endswith(".bin") else None
        if facts and facts["bridge"] and facts["chip"] == chip:
            return path
    return None


def putback(wanted, path, force):
    port = named_port(wanted, "putback")
    if not path.endswith(".bin"):
        raise Refused("%s is not a copy (.bin)" % path)
    facts = told(path)
    if facts is None:
        raise Refused("%s is not whole, or not what was saved (its .json is beside it): nothing was written" % path)
    chip = chip_of(port.device)
    if facts["chip"] != chip and not force:
        raise Refused("%s is the copy of the chip %s, not of the one on %s (%s): nothing was written (force: all the same)" %
                      (path, facts["chip"], port.device, chip))
    try:
        # (not started between the two: the bridge would write in its flash, and take the port)
        esptool(port.device, "write_flash", "-z", *KEEP, "0x0", path, after="no_reset")
        esptool(port.device, "verify_flash", *KEEP, "0x0", path, after="no_reset")
    except Refused as why:
        raise Refused("%s. The board may be half written: run this again" % why)
    return "is again what it was on %s, compared with %s%s. Press RESET" % (
        facts["date"], path, ": the bridge, its USB port is for the R4 again" if facts["bridge"] else "")


def reset(device):
    """Starts the program: after esptool the chip stays in its bootloader (as bridge/tools/upload_reset.py)"""
    link = serial.Serial()
    link.port, link.baudrate = device, 115200
    link.dtr = link.rts = False
    link.open()
    time.sleep(0.1)
    link.rts = True
    time.sleep(0.2)
    link.rts = False
    time.sleep(0.1)
    link.close()


def version_by_usb(number, device):
    """The version the board says once it has started, None without an answer. Its port may have gone and come back under another name"""
    flash_backup.serial = serial
    end, started = time.monotonic() + USB_START_S, False
    while time.monotonic() < end:
        device = next((port.device for port in serial.tools.list_ports.comports() if number and port.serial_number == number), device)
        try:
            if not started:
                reset(device)
                started = True
            flash_backup.open_usb(device)
            answer = flash_backup.usb_answer("v", flash_backup.FIRST_ANSWER_S) or ""
            found = re.search(r"^VERSION (.+)$", answer, re.M)
            if found:
                return found.group(1).strip()
        except (OSError, SystemExit):   # (not back yet, or not started yet)
            pass
        finally:
            if flash_backup.usb is not None:
                flash_backup.usb.close()
                flash_backup.usb = None
        time.sleep(0.5)
    return None


def usb(wanted, force, mode=None):
    build = CRASH_BUILD if mode == "crash" else BUILD
    image, version = built(mode == "crash")
    table = read(os.path.join(build, "partitions.bin"))
    bootloader, choice = read(os.path.join(build, "bootloader.bin")), read(BOOT_APP0)
    new_rows = parse_table(table)
    port = named_port(wanted, mode) if mode else choose_port(wanted)
    force = force and wanted   # never on a board nobody named

    with tempfile.TemporaryDirectory() as folder:
        board_table = read_flash(port.device, TABLE_AT, TABLE_SIZE, folder)
        board_rows = parse_table(board_table)

        def piece(address, size):
            return read_flash(port.device, address, size, folder)
        kind = who(board_table, board_rows, piece)
        again = "sh tools/check.sh deploy esp32 usb %s" % port.device
        if mode == "convert":
            if kind == "machine":
                raise Refused("the board on %s is the machine already: nothing was written, RESET starts it. To update it: %s" % (port.device, again))
            chip = chip_of(port.device)
            copy = copy_of_bridge(chip)
            if not copy and force and runs_bridge(piece):   # it can still be copied; and there are two boards that can be the bridge (the NANO): not the wrong one
                raise Refused("the board on %s (chip %s) starts the bridge, and that chip has no good copy: nothing was written, RESET starts it. Is it the right board? If so, copy "
                              "it first: python machine/tools/esp32_deploy.py save %s" % (port.device, chip, port.device))
            if not copy and not force:
                raise Refused("no good copy of the bridge of this chip (%s) in %s: nothing was written. First: python machine/tools/esp32_deploy.py save %s. If the "
                              "bridge is already written over, no copy can be made any more: %s convert force, and the way back is to build the bridge again" %
                              (chip, private_folder(), port.device, again))
        elif kind == "bridge":
            raise Refused("the board on %s is the BRIDGE, or still holds its program: nothing was written, RESET starts it. To make it the machine, for good: %s convert" % (port.device, again))
        if kind == "other" and not wanted:
            raise Refused("the board on %s holds another program: nothing was written. If it is the one: %s" % (port.device, again))

        # Without data of the machine there is nothing to keep, whatever its table was
        old, new = (data_zones(board_rows) if kind == "machine" else {}), data_zones(new_rows)
        moved = [row for name, row in old.items() if new.get(name) != row]
        if moved and not force:
            raise Refused("the layout of the flash changes, the data of %s would be lost: nothing was written, RESET starts the board. Save them first "
                          "(python machine/tools/mapping/flash_backup.py save --esp32), then: %s force" % (shown(moved), again))
        pieces = plan(new_rows, [row for name, row in old.items() if row not in moved], bootloader, table, choice, image)

        arguments = ["write_flash", "-z", "--flash_mode", "dio", "--flash_freq", "80m", "--flash_size", "16MB"]   # as PlatformIO does for this board
        for address, name, data in pieces:
            path = os.path.join(folder, "%x.bin" % address)
            with open(path, "wb") as file:
                file.write(data)
            arguments += [hex(address), path]
        if mode == "convert":
            try:
                esptool(port.device, "erase_flash", after="no_reset")
            except Refused as why:   # what is left may still look like the bridge: the usual words would refuse it
                raise Refused("%s. The chip may be partly erased: run the same line again, with convert" % why)
        try:
            esptool(port.device, *arguments)
        except Refused as why:
            raise Refused("%s%s" % (why, ". The chip is erased and starts nothing: %s ends the work" % again if mode == "convert" else ""))

    data = "the whole chip was erased, the way back to the bridge is " + (copy or "to build it again") if mode == "convert" else "no data of the machine was there" if kind != "machine" else "the data moved with the layout are lost: " + shown(moved) if moved else \
        "settings, learned values, profiles and journal not touched: " + shown(old.values())
    runs = version_by_usb(port.serial_number, port.device)
    if runs != version:
        raise Refused("written on %s (%s), but %s: press RESET, then ask v on the console" %
                      (port.device, data, "it says it runs '%s', not '%s'" % (runs, version) if runs else "it does not say its version"))
    crash = "THE CRASH TEST, for the bench only (to take it off: %s): " % again if mode == "crash" else ""
    return "%swritten by the USB (%s), it runs %s; %s" % (crash, port.device, version, data)


def main(arguments):
    force = "force" in arguments
    mode = next((word for word in ("convert", "crash") if word in arguments), None)
    words = [word for word in arguments if word not in ("force", mode)]
    if words[:1] == ["wifi"] and len(words) == 2 and not mode:
        work = lambda: wifi(words[1], force)
    elif words[:1] == ["usb"] and len(words) <= 2:
        work = lambda: usb(words[1] if len(words) == 2 else None, force, mode)
    elif words[:1] == ["save"] and len(words) == 2 and not mode:
        work = lambda: save(words[1])
    elif words[:1] == ["putback"] and len(words) == 3 and not mode:
        work = lambda: putback(words[1], words[2], force)
    else:
        sys.exit(__doc__)
    try:
        print("ok   ESP32 " + work())
        return 0
    except PutOff as why:
        print("WAIT ESP32 %s" % why)
        return 2
    except Refused as why:
        print("FAIL ESP32: %s" % why)
        return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
