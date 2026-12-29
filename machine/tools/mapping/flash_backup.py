#!/usr/bin/env python3
"""The backup of the machine on the PC, and its way back: the settings, what the machine learned, and on the ESP32 its profiles. Two uses:
  - the ESP32: for a board that dies, a file system that cannot be read, a layout of the flash that changes. An update keeps the data by itself: a backup now and then
    is enough, and one before an update that changes the layout;
  - the R4: its data flash takes its defaults when its layout changes (storage/FlashMap.h: no migration in the firmware), and its values go to the ESP32.

    python tools/mapping/flash_backup.py save [folder] [--esp32 | --port COM7]
    python tools/mapping/flash_backup.py restore <folder> [--esp32 | --port COM7] [--yes] [--partial]
    python tools/mapping/flash_backup.py list [folder]

Which machine: the R4 through the bridge (environment variable BRIDGE, default coffee-screen.local); --esp32: the ESP32 by the Wi-Fi (ESP32, default
coffee-screen-esp32.local); --port: the ESP32 by its USB, without its profiles, which the console does not give (its port: python -m serial.tools.list_ports).

save: a new folder, logs/backup_<machine>_<date> of the main checkout by default (not in git); an existing one is never written over. summary.txt says what is in it.
restore: shows what will change, asks (--yes: no question), writes the profiles, then the values, reads all of it back and compares. What is right already is not sent: after a
failure, run it again. A backup that is not whole is refused; --partial takes what is good in it, if it is the only copy. The one of an R4 goes to the ESP32, not the
other way. The machine must be at rest, for both.

What is carried: every line SET of "s" and of "s @<slot>" for each profile (the settings, the stop delays, the losses, the first drop), the pressure of the
OPV shown by "b", the profiles kept in files and the removal of those of the firmware. The settings of the water tank (tankfull, tankempty, waterlook) are listed, so
carried, only when their sensor is detected: keep it plugged for both steps. The values of a slot are set only if it has the same profile on both sides.
What is only kept as text: the journal and its curves (j), the fast curves of the bridge (/fast), the whole curves of the ESP32 (/curve, tools/journal/curve_file.py reads them), the log of the restarts (p), the version (v), the profiles of the firmware.
Not carried: the profile chosen on the machine (turn the encoder), the zero of the pressure (c zero: the console cannot set it, and another board has another
converter), and the values a profile does not list (it does not use them). The values are those the console prints (two decimals for the delays).
Standard library only, and pyserial for --port (pip install pyserial, or the python of PlatformIO, which has it). Tests: test/flash_backup_test.py.
"""
import argparse
import hashlib
import http.client
import json
import os
import re
import struct
import subprocess
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
import zlib

try:
    import serial   # pyserial, for --port only
    import serial.tools.list_ports
except ImportError:
    serial = None

BRIDGE = os.environ.get("BRIDGE", "coffee-screen.local")
ESP32 = os.environ.get("ESP32", "coffee-screen-esp32.local")
MACHINE = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))

ANSWER_TIMEOUT_S = 30    # as the request to the bridge
QUIET_S = 0.4            # an answer without the line END is over when nothing came for this long (FREE_ANSWER_QUIET_MS of the bridge)
FIRST_ANSWER_S = 2       # the ESP32 may miss the first command: it only sees that a computer reads once it has taken something

usb = None               # the port of --port, open; None: by the network
host = BRIDGE            # its address
kind = "r4"              # the machine that answers: "r4" or "esp32"

MANIFEST = "backup.json"     # what the folder holds, with the hash of each file; the backups made before 2026-12-29 have none
SUMMARY = "summary.txt"
PROFILE_LIST = "profiles.json"


class Stopped(Exception):
    """Nothing more can be asked of the machine, or must not"""


def whole(name, text):
    """Whether the file of a backup has its last line: a value missing from it would be lost without a word"""
    if name == "s" or name.startswith("s_"):
        return re.search(r"^END$", text, re.M) is not None
    if name == "b":
        return re.search(r"OPV stored (none|[0-9.]+ bar)", text) is not None
    return True


def open_usb(port):
    """Opens the port of the ESP32 without restarting it: on its USB, RTS resets the chip and DTR chooses the bootloader"""
    global usb
    if serial is None:
        sys.exit("--port needs pyserial: pip install pyserial")
    usb = serial.Serial()
    usb.port, usb.baudrate, usb.timeout, usb.write_timeout = port, 115200, 0.05, 5
    usb.dtr = usb.rts = False
    try:
        usb.open()
        usb.write(b"\n")   # ends what another program may have left without its newline
        for _ in range(3):
            if usb_answer("v", FIRST_ANSWER_S) is not None:
                return
    except OSError as error:   # (those of pyserial too)
        sys.exit("%s cannot be used (%s): is it the port of the machine, and closed in the other tools?" % (port, error))
    sys.exit("No answer from %s: is it the machine on this port?" % port)


def usb_answer(text, timeout):
    """The answer to one line, None when it is not whole after `timeout` seconds. A list (s, j) ends with its line END, or is an error."""
    a_list = re.match(r"(s|s @\d+|j)$", text) is not None
    usb.reset_input_buffer()
    usb.write((text + "\n").encode("ascii"))
    received = b""
    start = last = time.monotonic()
    while time.monotonic() - start < timeout:
        more = usb.read(4096)
        if more:
            received += more
            last = time.monotonic()
        answer = received.decode("utf-8", "replace").replace("\r", "")
        if not answer.strip() or not answer.endswith("\n"):
            continue
        if a_list and not answer.startswith("ERR"):
            if answer.endswith("\nEND\n"):
                return answer
        elif time.monotonic() - last >= QUIET_S:
            return answer
    return None


def command(text):
    """The whole answer of the machine to a line of the console"""
    if usb is None:
        status, answer = request("/command?c=" + urllib.parse.quote(text), b"")
        if status != 200:   # (206: a cut answer)
            raise Stopped("no whole answer to '%s' (status %d)" % (text, status))
        return answer.decode("utf-8", "replace").replace("\r", "")
    problem = "nothing, or cut"
    try:
        answer = usb_answer(text, ANSWER_TIMEOUT_S)
        if answer is not None:
            return answer
    except OSError as error:
        problem = error
    raise Stopped("no whole answer to '%s' (%s)" % (text, problem))


def request(path, body=None, form="application/json"):
    """(status, bytes) of the web server; with a body, even an empty one, a POST"""
    headers = {"X-Coffee": "1", "Content-Type": form} if body is not None else {}
    try:
        with urllib.request.urlopen(urllib.request.Request("http://" + host + path, data=body, headers=headers), timeout=30) as answer:
            return answer.status, answer.read()
    except urllib.error.HTTPError as error:
        with error:
            return error.code, error.read()
    except (OSError, http.client.HTTPException) as error:   # (the second: a body shorter than announced)
        raise Stopped("no whole answer from %s to %s (%s)" % (host, path, error))


def state_of(address):
    """What the board says of itself, None without an answer"""
    try:
        with urllib.request.urlopen("http://%s/state" % address, timeout=5) as answer:
            state = json.loads(answer.read().decode("utf-8", "replace"))
            return state if isinstance(state, dict) else None
    except (OSError, http.client.HTTPException, ValueError):   # (restarting, cut, not JSON)
        return None


def is_machine(state):
    """The ESP32 that is the machine (link/WebXiao.cpp), not the bridge, the same board whose /state has the same keys but the last one"""
    return "machineOff" in state and "the machine is this board" in str(state.get("usb"))


def find_machine(port, esp32):
    global host, kind, usb
    usb = None
    if port:
        open_usb(port)
        vendor = next((p.vid for p in serial.tools.list_ports.comports() if p.device.lower() == port.lower()), None)
        kind = "r4" if vendor == 0x2341 else "esp32"
        return
    host = ESP32 if esp32 else BRIDGE
    state = state_of(host) or state_of(host)
    if state is None:
        raise Stopped("no answer from " + host)
    kind = "esp32" if is_machine(state) else "r4"
    if esp32 and kind != "esp32":
        raise Stopped("%s is not the machine on its ESP32 (the bridge?)" % host)


def check_at_rest():
    # A value that does not exist: refused as busy first, and never written (console/ConsoleCommands.cpp)
    if command("s @0 defaults 2").startswith("ERR busy"):
        raise Stopped("the machine is in use: run this again when it is at rest")


# ---------------------------------------------------------------- What a backup holds

class Backup:
    def __init__(self):
        self.texts = {}       # the answers of the console by name: s, s_<slot>, b, p, v, j; and fast_<number>
        self.curves = {}      # the files of the curves of the ESP32, by number
        self.profiles = None  # the list of the web server ([{"id", "slot", "from"...}]); None: not known (the R4, or by the USB)
        self.jsons = {}       # the text of each, by id
        self.info = {}        # backup.json


def parse(listing):
    """The slots of the menu, then the lines SET of the profile and of the machine: [(name, value)] each."""
    slots = [int(m.group(1)) for m in re.finditer(r"^PROFILE (\d+) ", listing, re.M)]
    profile, machine, target = [], [], None
    for line in listing.splitlines():
        if line.startswith("EDIT"):
            target = profile
        elif line == "MACHINE":
            target = machine
        elif line.startswith("SET ") and target is not None:
            target.append(tuple(line.split()[1:3]))
    return slots, profile, machine


def names_of(texts):
    """{slot: name}, from the list of the settings"""
    return {int(slot): name for slot, name in re.findall(r"^PROFILE (\d+) [01] (.+)$", texts.get("s", ""), re.M)}


def chosen_of(texts):
    found = re.search(r"^(?:UTILITY|PROFILE \d+ 1) (.+)$", texts.get("s", ""), re.M)
    return found.group(1) if found else None


def owners_of(backup, by_id):
    """{slot: its profile}, by the id (the list of the web server) or by the name"""
    if by_id:
        return {entry["slot"]: entry["id"] for entry in backup.profiles if not entry["utility"]}
    return names_of(backup.texts)


def found_in(text, pattern):
    found = re.search(pattern, text)
    return found.group(1) if found else None


def opv_of(text):
    return found_in(text, r"OPV stored ([0-9.]+) bar")


def zero_of(text):
    return found_in(text, r"\bzero ([0-9.]+)")


def values_of(texts):
    """{(slot or 'machine', name): value}"""
    values = {("machine", name): value for name, value in parse(texts.get("s", ""))[2]}
    for name, text in texts.items():
        if re.match(r"s_\d+$", name):
            values.update({(int(name[2:]), setting): value for setting, value in parse(text)[1]})
    if opv_of(texts.get("b", "")):
        values[("machine", "opv")] = opv_of(texts["b"])
    return values


def checked(name, text):
    if not whole(name, text):
        raise Stopped("the answer '%s' is cut:\n%s" % (name, text))
    return text


def read_values():
    """What a restore compares: the values and, when they can be read, the profiles"""
    now = Backup()
    now.texts["s"] = checked("s", command("s"))
    slots = parse(now.texts["s"])[0]
    if not slots:
        raise Stopped("the machine does not answer the command s:\n" + now.texts["s"])
    for slot in slots:
        now.texts["s_%d" % slot] = checked("s_%d" % slot, command("s @%d" % slot))
    now.texts["b"] = checked("b", command("b"))
    if kind == "esp32" and usb is None:
        now.profiles = read_profile_list()
    return now


def read_profile_list():
    status, answer = request("/profiles")
    try:
        entries = json.loads(answer.decode("utf-8"))
        if status == 200 and all({"id", "slot", "name", "utility", "from", "problem"} <= set(entry) for entry in entries):
            return entries
    except (ValueError, TypeError):
        pass
    raise Stopped("the list of the profiles cannot be read (status %d)" % status)


def read_profile(name):
    """The text of a profile, None when the machine cannot read its file"""
    status, answer = request("/profiles?id=" + urllib.parse.quote(name))
    if status not in (200, 404, 410):
        raise Stopped("the profile %s cannot be read (status %d)" % (name, status))
    return answer if status == 200 else None


def removed_from(version, entries):
    """The profiles of the firmware that the owner removed. The machine does not tell them: they are those of its version, in git, that it does not have. None: not known"""
    commit = re.match(r"([0-9a-f]{7,}) ", version)   # (+dirty: its profiles may not be those of the commit)
    if not commit:
        return None
    try:
        listed = subprocess.run(["git", "ls-tree", "--name-only", commit.group(1), "docs/profiles/"], cwd=MACHINE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    except OSError:
        return None
    names = re.findall(r"^docs/profiles/(\w+)\.json$", listed.stdout.decode("utf-8", "replace"), re.M)
    return sorted(set(names) - {entry["id"] for entry in entries}) if listed.returncode == 0 and names else None


def read_fast_curves(backup, missing):
    """The curves at 100 ms that the bridge keeps, to be read only: one that does not come does not stop the backup"""
    try:
        status, answer = request("/fast")
        if status != 200:
            raise Stopped("status %d" % status)
        for number, _, size in re.findall(r"^(\d+) (\d+) (\d+)$", answer.decode("ascii", "replace"), re.M):
            status, curve = request("/fast?n=" + number)
            if status == 200 and len(curve) == int(size):
                backup.texts.setdefault("fast_" + number, curve.decode("utf-8", "replace"))
            else:
                missing.append("the fast curve of the coffee " + number)
    except Stopped as why:
        missing.append("fast curves (%s)" % why)


def read_curve_files(backup, missing):
    """The whole curve of each line of the journal, to be read only: one that does not come does not stop the backup"""
    try:
        for number in re.findall(r"^#(\d+) ", backup.texts["j"], re.M):
            status, curve = request("/curve?n=" + number)
            if status == 200 and curve[:4] == b"CRV1" and struct.unpack("<I", curve[4:8])[0] == zlib.crc32(curve[8:]):
                backup.curves[number] = curve
            else:
                missing.append("the curve of the coffee " + number)
    except Stopped as why:
        missing.append("whole curves (%s)" % why)


def read_all():
    backup, missing = read_values(), []
    for name in ("p", "v", "j"):
        backup.texts[name] = checked(name, command(name))
    version = found_in(backup.texts["v"], r"VERSION (.+)") or "unknown"

    removed = []
    if backup.profiles is not None:
        for entry in backup.profiles:
            text = read_profile(entry["id"]) if re.match(r"\w+$", entry["id"]) else None
            if text is not None:
                backup.jsons[entry["id"]] = text
            if text is None or entry["problem"]:
                missing.append("the profile %s: %s" % (entry["id"], entry["problem"] or "its text cannot be read"))
        removed = removed_from(version, backup.profiles)
        if removed is None:
            missing.append("the profiles of the firmware that were removed, if any (its version is not a commit of this repository)")
    elif kind == "esp32":
        missing.append("the profiles and the whole curves (the USB console does not give them: --esp32, by the Wi-Fi)")
    if usb is None:
        (read_curve_files if kind == "esp32" else read_fast_curves)(backup, missing)
    backup.info = {"kind": kind, "by": "usb" if usb is not None else "wifi", "date": time.strftime("%Y-%m-%d %H:%M:%S"), "version": version, "removed": removed,
                   "missing": missing}
    return backup


def files_of(backup):
    """{path in the folder: bytes}"""
    files = {name + ".txt": text.encode("utf-8") for name, text in backup.texts.items()}
    files.update({"curves/%s.bin" % number: curve for number, curve in backup.curves.items()})
    if backup.profiles is not None:
        files[PROFILE_LIST] = json.dumps(backup.profiles, indent=1).encode()
        files.update({"profiles/%s.json" % name: text for name, text in backup.jsons.items()})
    return files


def load(folder):
    """(the backup, what is wrong with it: a list of lines). A file that is not the one that was written is left out"""
    backup, wrong, found = Backup(), [], {}
    for base, _, names in os.walk(folder):
        for name in names:
            path = os.path.join(base, name)
            with open(path, "rb") as file:
                found[os.path.relpath(path, folder).replace(os.sep, "/")] = file.read()
    if MANIFEST not in found and "s.txt" not in found:
        raise Stopped("%s is not a backup" % folder)

    if MANIFEST in found:
        try:
            backup.info = json.loads(found[MANIFEST].decode("utf-8"))
            hashes = backup.info["sha256"]
            backup.info["kind"], backup.info["version"], backup.info["missing"], backup.info["removed"]   # (KeyError)
        except (ValueError, KeyError, TypeError):
            raise Stopped("%s: %s is damaged" % (folder, MANIFEST))
        for name, digest in hashes.items():
            if hashlib.sha256(found.get(name, b"")).hexdigest() != digest:
                wrong.append("%s is %s" % (name, "damaged" if name in found else "not there"))
                found.pop(name, None)
        found = {name: data for name, data in found.items() if name in hashes}
    else:
        backup.info = {"kind": "r4", "by": "wifi", "date": "before 2026-12-29", "version": found_in(found.get("v.txt", b"").decode("utf-8", "replace"), r"VERSION (.+)")
                       or "unknown", "removed": [], "missing": []}

    for name, data in found.items():
        if name.endswith(".txt") and name != SUMMARY and "/" not in name:
            backup.texts[name[:-4]] = data.decode("utf-8", "replace")
    backup.curves = {name[7:-4]: data for name, data in found.items() if re.match(r"curves/\d+\.bin$", name)}
    if PROFILE_LIST in found:
        backup.profiles = json.loads(found[PROFILE_LIST].decode("utf-8"))
        backup.jsons = {name[9:-5]: data for name, data in found.items() if re.match(r"profiles/\w+\.json$", name)}

    if MANIFEST not in found and "sha256" not in backup.info:
        wrong += ["%s.txt is not there" % name for name in ["b"] + ["s_%d" % slot for slot in parse(backup.texts["s"])[0]] if name not in backup.texts]
    wrong += ["%s.txt is cut" % name for name, text in backup.texts.items() if not whole(name, text)]
    return backup, wrong


def summary(backup):
    """What a person wants to know of it"""
    info, texts = backup.info, backup.texts
    values, names = values_of(texts), names_of(texts)
    board = "ESP32" if info["kind"] == "esp32" else "Nano R4"
    lines = ["Backup of the machine (%s, by the %s) of %s" % (board, "USB" if info["by"] == "usb" else "Wi-Fi", info["date"]), "Firmware: " + info["version"], ""]
    if backup.profiles is not None:
        lines.append("Profiles (slot, name, id):")
        for entry in backup.profiles:
            origin = {"file": "in a file", "firmware": "of the firmware"}.get(entry["from"], "none")
            lines.append("  %s  %-10s %-20s %s%s" % ("-" if entry["utility"] else entry["slot"], entry["name"], entry["id"], origin,
                                                    ", PROBLEM: " + entry["problem"] if entry["problem"] else ""))
        if info["removed"]:
            lines.append("  removed from the machine: " + ", ".join(info["removed"]))
        lines.append("")
    for where in ["machine"] + sorted({key[0] for key in values if key[0] != "machine"}):
        title = "Machine" if where == "machine" else "Slot %d, %s" % (where, names.get(where, "?"))
        lines.append("%s: %s" % (title, "  ".join("%s %s" % (name, value) for (place, name), value in values.items() if place == where)))
    journal = texts.get("j", "")
    lines += ["", "To be read, not restored: %d lines of journal and %d curves (j.txt), %d fast curves (fast_<n>.txt), %d whole curves (curves/<n>.bin)" % (
        len(re.findall(r"^#\d+ ", journal, re.M)), len(re.findall(r"^CURVE ", journal, re.M)), sum(1 for name in texts if name.startswith("fast_")), len(backup.curves)),
              "Not restored: the zero of the pressure (%s of the 5 V; take it again: c zero), the profile chosen (%s)" % (
                  zero_of(texts.get("b", "")) or "unknown", chosen_of(texts) or "unknown")]
    lines += ["MISSING: " + line for line in info["missing"]]
    return "\n".join(lines) + "\n"


# ---------------------------------------------------------------- save, list

def logs():
    """The folder of the measurements, outside of git: the one of the main checkout, a worktree is deleted one day"""
    root = os.path.dirname(MACHINE)
    try:
        with open(os.path.join(root, ".git"), encoding="utf-8") as link:   # (a file in a worktree only)
            root = re.sub(r"[/\\]\.git[/\\]worktrees[/\\].*", "", link.read().replace("gitdir:", "", 1).strip())
    except OSError:
        pass
    return os.path.join(root, "logs")


def save(folder):
    folder = os.path.normpath(folder or os.path.join(logs(), "backup_%s_%s" % (kind, time.strftime("%Y-%m-%d_%H%M%S"))))
    if os.path.exists(folder) and (not os.path.isdir(folder) or os.listdir(folder)):
        raise Stopped(folder + " exists: it is not overwritten (after flashing, the command is restore)")
    check_at_rest()
    backup = read_all()
    files = files_of(backup)
    backup.info["sha256"] = {name: hashlib.sha256(data).hexdigest() for name, data in files.items()}
    files[SUMMARY] = summary(backup).encode("utf-8")
    files[MANIFEST] = json.dumps(backup.info, indent=1).encode()

    # Written apart, then named: a folder with this name is whole
    part = folder + ".part"
    try:
        for name, data in files.items():
            path = os.path.join(part, *name.split("/"))
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, "wb") as out:
                out.write(data)
        if os.path.isdir(folder):
            os.rmdir(folder)   # (empty)
        os.rename(part, folder)
    except OSError as error:
        raise Stopped("the folder cannot be written (%s)" % error)
    print("%d values, %d profiles saved in %s (%s, %s)" % (len(values_of(backup.texts)), len(backup.jsons), folder, kind, backup.info["version"]))
    for line in backup.info["missing"]:
        print("MISSING: " + line)


def show(folder):
    if folder:
        backup, wrong = load(folder)
        verdict = "The files are whole, but the backup is not complete: see MISSING" if backup.info["missing"] else "The backup is whole"
        print(summary(backup) + ("\n".join("WRONG: " + line for line in wrong) or verdict))
        return
    place = logs()
    for name in sorted(os.listdir(place)) if os.path.isdir(place) else []:
        path = os.path.join(place, name)
        if os.path.isdir(path) and any(os.path.exists(os.path.join(path, file)) for file in (MANIFEST, "s.txt")):
            try:
                backup, wrong = load(path)
                print("%-45s %-5s %s, %d values%s" % (name, backup.info["kind"], backup.info["version"], len(values_of(backup.texts)), ", NOT WHOLE" if wrong else ""))
            except Stopped as why:
                print("%-45s NOT WHOLE: %s" % (name, why))
    print("(in %s)" % os.path.normpath(place))


# ---------------------------------------------------------------- restore

def to_send(entry, text):
    """The text of a profile that will take the slot it had: without a "slot" the machine would give it the first free one"""
    if entry["utility"] or "slot" in json.loads(text.decode("utf-8")):
        return text
    return text.replace(b"{", b'{"slot": %d, ' % entry["slot"], 1)


def plan_profiles(backup, now):
    """([(id, why) to remove], [(entry, text) to send], [lines to say]). Nothing of the machine that the backup does not name goes, but what is in the way"""
    remove, send, say = [], [], []
    if backup.profiles is None or now.profiles is None:
        return remove, send, say
    there = {entry["id"]: entry for entry in now.profiles}
    for name in backup.info["removed"] or []:
        if name in there and there[name]["from"] == "firmware":
            remove.append((name, "it was removed in the backup"))

    for entry in backup.profiles:
        name = entry["id"]
        if entry["from"] != "file" and not entry["problem"]:
            continue
        if entry["problem"] or name not in backup.jsons:
            say.append("NOT RESTORED, the profile %s: the backup has no good file of it" % name)
            continue
        text = to_send(entry, backup.jsons[name])
        for other in now.profiles:
            same_slot = not other["utility"] and not entry["utility"] and other["slot"] == entry["slot"]
            same_place = other["utility"] == entry["utility"] and (entry["utility"] or same_slot)
            if (other["id"] == name and not same_place) or (other["id"] != name and same_slot):
                if other["id"] not in [removed for removed, _ in remove]:
                    remove.append((other["id"], "in the way of %s, slot %s" % (name, entry["slot"])))
        if name not in there or there[name]["from"] != "file" or there[name]["problem"] or read_profile(name) != text:
            send.append((entry, text))

    ours = {entry["id"] for entry in backup.profiles} | {name for name, _ in remove}
    say += ["left as it is, the profile %s: not in the backup" % name for name in there if name not in ours]
    say += ["left as it is, the file of the profile %s: the backup had the one of the firmware" % entry["id"] for entry in backup.profiles
            if entry["from"] == "firmware" and not entry["problem"] and there.get(entry["id"], {}).get("from") == "file"]
    return remove, send, say


def wanted_values(backup, now, coming=None):
    """({key: value} to have, [lines for the slots that are left]). coming: {slot: profile} once the profiles are restored, if they are not yet"""
    by_id = backup.profiles is not None and now.profiles is not None
    mine, theirs = owners_of(backup, by_id), dict(owners_of(now, by_id) if coming is None else coming)
    names, left, wanted = names_of(backup.texts), {}, {}
    for (where, name), value in values_of(backup.texts).items():
        if where != "machine" and (where not in mine or mine[where] != theirs.get(where)):
            left[where] = "NOT RESTORED, the values of the slot %d: %s in the backup, %s on the machine" % (where, names.get(where, "?"), theirs.get(where, "nothing"))
        else:
            wanted[(where, name)] = value
    return wanted, [left[slot] for slot in sorted(left)]


def change_profile(path, body, what):
    """None once it is done, else why the machine refuses it"""
    status, answer = request(path, body)
    text = answer.decode("utf-8", "replace").strip()
    if status == 200:
        return None
    if status != 400:   # 409: in use; 500: the flash; anything else: not this machine
        raise Stopped("%s: %s" % (what, text or "status %d" % status))
    return text


def restore(folder, yes, partial):
    backup, wrong = load(folder)
    for line in wrong:
        print("NOT WHOLE: " + line)
    if wrong and not partial:
        raise Stopped("this backup is not whole: nothing was changed (--partial restores what is good in it)")
    if backup.info["kind"] == "esp32" and kind == "r4":
        raise Stopped("this is a backup of the ESP32, the machine is the Nano R4: its slots may be those of other profiles")
    check_at_rest()

    # What will change
    now = read_values()
    remove, send, say = plan_profiles(backup, now)
    by_id = backup.profiles is not None and now.profiles is not None
    coming = owners_of(now, by_id)
    if by_id:
        coming = {slot: name for slot, name in coming.items() if name not in [removed for removed, _ in remove]}
        coming.update({entry["slot"]: entry["id"] for entry, _ in send if not entry["utility"]})
    wanted, left = wanted_values(backup, now, coming)
    here, new_slots = values_of(now.texts), {slot for slot, name in coming.items() if owners_of(now, by_id).get(slot) != name}
    changes = [(key, value) for key, value in wanted.items() if key[0] in new_slots or here.get(key) != value]
    not_sent = [entry["id"] for entry in backup.profiles or [] if entry["from"] == "file"] if now.profiles is None else []

    def shown(key):
        return "%s %s" % ("machine" if key[0] == "machine" else "slot %d" % key[0], key[1])
    print("Backup: %s, %s, firmware %s" % (backup.info["kind"], backup.info["date"], backup.info["version"]))
    for name, why in remove:
        print("  REMOVE the profile %s (%s)" % (name, why))
    for entry, _ in send:
        print("  write the profile %s (%s, slot %s)" % (entry["id"], entry["name"], "-" if entry["utility"] else entry["slot"]))
    for key, value in changes:
        print("  %-22s %s -> %s%s" % (shown(key), "new profile" if key[0] in new_slots else here.get(key, "not listed"), value,
                                     "  (THE BOILER HEATS)" if key == ("machine", "boiler") and value == "1" else ""))
    for line in say + left:
        print("  " + line)
    if not_sent:
        print("  NOT RESTORED, the profiles %s: the USB cannot write them (--esp32, by the Wi-Fi)" % ", ".join(not_sent))
    zeros = zero_of(backup.texts.get("b", "")), zero_of(now.texts["b"])
    if zeros[0] != zeros[1]:
        print("  not carried, the zero of the pressure (%s in the backup, %s on the machine): c zero, at rest and without pressure" % zeros)
    if chosen_of(backup.texts) != chosen_of(now.texts):
        print("  not carried, the profile chosen (%s): turn the encoder" % chosen_of(backup.texts))

    work = len(remove) + len(send) + len(changes)
    if work and not yes:
        try:
            agreed = input("%d changes. Write them to the machine? [y/N] " % work).strip().lower() in ("y", "yes", "o", "oui")
        except EOFError:
            agreed = False
        if not agreed:
            raise Stopped("not agreed: nothing was changed (--yes: without the question)")

    # The profiles first: a slot that changes hands loses its values
    todo = ["remove " + name for name, _ in remove] + ["profile " + entry["id"] for entry, _ in send] + ["%s = %s" % (shown(key), value) for key, value in changes]
    done, refused = [], 0
    try:
        for name, _ in remove:
            why = change_profile("/profiles/remove?id=" + urllib.parse.quote(name), b"", "the removal of " + name)
            if why:
                refused += 1
                print("REFUSED, the removal of %s: %s" % (name, why))
            done.append(todo.pop(0))
        for entry, text in send:
            name = entry["id"]
            why = change_profile("/profiles", text, "the profile " + name)
            if not why and read_profile(name) != text:
                why = "the machine does not give back the same text"
            if why:
                refused += 1
                print("REFUSED, the profile %s: %s" % (name, why))
            done.append(todo.pop(0))

        if remove or send:   # what the machine has now, not what was foreseen
            now = read_values()
            here = values_of(now.texts)
            wanted, left = wanted_values(backup, now)
        for key, value in changes:
            if key in wanted and here.get(key) != value:
                line = "s %s %s" % (key[1], value) if key[0] == "machine" else "s @%d %s %s" % (key[0], key[1], value)
                answer = command(line).strip()
                if answer.startswith("ERR busy"):
                    raise Stopped("the machine is in use")
                if not answer.startswith("OK"):
                    refused += 1
                    print("%-28s %s" % (line, answer))
            done.append(todo.pop(0))
        after = read_values()
    except Stopped as why:
        print("DONE: %s" % (", ".join(done) or "nothing"))
        print("NOT DONE, or not known: %s" % (", ".join(todo) or "the reading back"))
        raise Stopped("%s. The restore is not finished nor verified: run it again, what is done is not sent twice" % why)

    got = values_of(after.texts)
    different = [(key, value, got.get(key)) for key, value in wanted.items() if got.get(key) != value]
    for key, value, machine_has in different:
        print("DIFFERENT %s: saved %s, the machine has %s" % (shown(key), value, machine_has))
    remove, send, say = plan_profiles(backup, after)
    for name in [name for name, _ in remove] + [entry["id"] for entry, _ in send]:
        print("DIFFERENT, the profile " + name)
    for line in left:
        print(line)
    print("%d values, %d set, %d refused, %d different after the restore" % (len(wanted), len(changes), refused, len(different)))
    for line in backup.info["missing"]:
        print("MISSING from the backup itself: " + line)
    lost = [line for line in say if line.startswith("NOT RESTORED")]
    if different or remove or send or left or lost or not_sent or wrong or refused:
        print("The backup is NOT restored whole: see above")
        return 1
    print("The machine has what is in the backup" + (", which is not complete: see MISSING" if backup.info["missing"] else ""))
    return 0


def main(arguments):
    options = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    options.add_argument("action", choices=("save", "restore", "list"))
    options.add_argument("folder", nargs="?")
    options.add_argument("--esp32", action="store_true")
    options.add_argument("--port")
    options.add_argument("--yes", action="store_true")
    options.add_argument("--partial", action="store_true")
    asked = options.parse_args(arguments)
    if (asked.action == "restore" and not asked.folder) or (asked.esp32 and asked.port):
        options.error("restore needs its folder; --esp32 or --port, not both")
    if asked.folder and asked.action != "save" and not os.path.isdir(asked.folder):
        sys.exit("no folder " + asked.folder)
    try:
        if asked.action == "list":
            show(asked.folder)
            return
        find_machine(asked.port, asked.esp32)
        if asked.action == "save":
            save(asked.folder)
        else:
            sys.exit(restore(asked.folder, asked.yes, asked.partial))
    except Stopped as why:
        sys.exit("STOPPED, %s%s" % (why, "" if asked.action != "save" else ". Nothing was saved"))
    finally:
        if usb is not None:
            usb.close()


if __name__ == "__main__":
    main(sys.argv[1:])
