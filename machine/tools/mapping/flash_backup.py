#!/usr/bin/env python3
"""Carries the settings and what the machine learned over a change of the layout of the data flash (storage/FlashMap.h), or from the R4 to the
ESP32, through the console of the machine: the firmware has no migration. The R4 is asked through the bridge (POST /command?c=...), the
ESP32 through its USB port (--port).

    python tools/mapping/flash_backup.py save <folder>      BEFORE flashing: the answers of the machine, as text files (a folder
                                                            that already holds a backup is refused)
    (flash the new firmware: its zones take their defaults)
    python tools/mapping/flash_backup.py restore <folder>   AFTER: every value is set again, then read back and compared

From the R4 to the ESP32: save <folder> with the bridge, then restore <folder> --port COM<n> with the ESP32 plugged in the computer (the
name of its port: python -m serial.tools.list_ports). --port also goes with save.

What is carried: every line SET of "s" and of "s @<slot>" for each profile (the settings, the stop delays, the losses, the first drop)
and the pressure of the OPV shown by "b". What is only kept as text: the journal (j), the log of the restarts (p), the version (v).
The settings of the water tank (tankfull, tankempty, waterlook) are listed, so carried, only when their sensor is detected: keep it
plugged for both steps.
Not carried: the profile chosen on the machine (turn the encoder), the zero of the pressure when it is not the nominal one (c zero;
to be taken on the ESP32 in any case, its converter is another one), and the values a profile does not list (it does not use them). The values are those the console prints (two decimals for the delays).
The machine must be at rest. The bridge: the environment variable BRIDGE (default coffee-screen.local). Standard library only, and
pyserial for --port (pip install pyserial, or the python of PlatformIO, which has it). Tests: test/flash_backup_test.py.
"""
import os
import re
import sys
import time
import urllib.parse
import urllib.request

try:
    import serial   # pyserial, for --port only
except ImportError:
    serial = None

BRIDGE = os.environ.get("BRIDGE", "coffee-screen.local")
UNFINISHED = "nothing was saved, or the restore is not finished nor verified. Run it again"


ANSWER_TIMEOUT_S = 30    # as the request to the bridge
QUIET_S = 0.4            # an answer without the line END is over when nothing came for this long (FREE_ANSWER_QUIET_MS of the bridge)
FIRST_ANSWER_S = 2       # the ESP32 may miss the first command: it only sees that a computer reads once it has taken something

usb = None               # the port of --port, open; None: through the bridge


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
    """The whole answer of the machine, or the end of the program"""
    if usb is None:
        return bridge_command(text)
    problem = "nothing, or cut"
    try:
        answer = usb_answer(text, ANSWER_TIMEOUT_S)
        if answer is not None:
            return answer
    except OSError as error:
        problem = error
    sys.exit("STOPPED, no whole answer to '%s' (%s): %s" % (text, problem, UNFINISHED))


def bridge_command(text):
    """The same through the bridge. It also gives a cut answer, with the status 206: it is refused like no answer."""
    url = "http://%s/command?c=%s" % (BRIDGE, urllib.parse.quote(text))
    request = urllib.request.Request(url, data=b"", headers={"X-Coffee": "1"}, method="POST")
    try:
        with urllib.request.urlopen(request, timeout=30) as answer:
            if answer.status == 200:
                return answer.read().decode("utf-8", "replace").replace("\r", "")
            problem = "cut, status %d" % answer.status
    except OSError as error:   # (the errors of urllib too)
        problem = error
    sys.exit("STOPPED, no whole answer to '%s' (%s): %s" % (text, problem, UNFINISHED))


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


def read_all():
    """The files of a backup, by name"""
    files = {"s": command("s")}
    slots, _, _ = parse(files["s"])
    if not slots:
        sys.exit("the machine does not answer the command s:\n" + files["s"])
    for slot in slots:
        files["s_%d" % slot] = command("s @%d" % slot)
    for name in ("b", "p", "v", "j"):
        files[name] = command(name)
    for name, text in files.items():
        if not whole(name, text):
            sys.exit("STOPPED, the answer '%s' is cut: %s\n%s" % (name, UNFINISHED, text))
    return files


def opv_of(text):
    found = re.search(r"OPV stored ([0-9.]+) bar", text)
    return found.group(1) if found else None


def values_of(files):
    """{(slot or 'machine', name): value} of a backup"""
    slots, _, machine = parse(files["s"])
    values = {("machine", name): value for name, value in machine}
    for slot in slots:
        for name, value in parse(files["s_%d" % slot])[1]:
            values[(slot, name)] = value
    if opv_of(files["b"]):
        values[("machine", "opv")] = opv_of(files["b"])
    return values


def save(folder):
    if os.path.exists(os.path.join(folder, "s.txt")):
        sys.exit(folder + " already holds a backup: it is not overwritten (after flashing, the command is restore)")
    files = read_all()
    os.makedirs(folder, exist_ok=True)
    for name, text in files.items():
        with open(os.path.join(folder, name + ".txt"), "w", encoding="utf-8", newline="\n") as out:
            out.write(text)
    print("%d values saved in %s (%s)" % (len(values_of(files)), folder, files["v"].splitlines()[0]))


def restore(folder):
    files = {}
    for name in os.listdir(folder):
        if name.endswith(".txt"):
            with open(os.path.join(folder, name), encoding="utf-8") as text:
                files[name[:-4]] = text.read()
    wanted = values_of(files)
    cut = [name for name, text in files.items() if not whole(name, text)]
    now = values_of(read_all())
    failed = 0
    for (where, name), value in wanted.items():
        if now.get((where, name)) == value:
            continue
        line = "s %s %s" % (name, value) if where == "machine" else "s @%d %s %s" % (where, name, value)
        answer = command(line).strip()
        if not answer.startswith("OK"):
            failed += 1
            print("%-28s %s" % (line, answer))
    after = values_of(read_all())
    different = [(key, value, after.get(key)) for key, value in wanted.items() if after.get(key) != value]
    for (where, name), value, got in different:
        print("DIFFERENT %s %s: saved %s, the machine has %s" % (where, name, value, got))
    print("%d values, %d set, %d refused, %d different after the restore" %
          (len(wanted), sum(1 for key in wanted if now.get(key) != wanted[key]), failed, len(different)))
    if cut:   # what it holds is set all the same: it may be the only copy
        print("INCOMPLETE BACKUP: values are missing from %s" % ", ".join(name + ".txt" for name in cut))
    sys.exit(1 if different or cut else 0)


def main(arguments):
    port = None
    if len(arguments) == 4 and arguments[2] == "--port":
        port = arguments.pop()
        arguments.pop()
    if len(arguments) != 2 or arguments[0] not in ("save", "restore"):
        sys.exit(__doc__)
    if port:
        open_usb(port)
    (save if arguments[0] == "save" else restore)(arguments[1])


if __name__ == "__main__":
    main(sys.argv[1:])
