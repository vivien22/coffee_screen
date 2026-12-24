#!/usr/bin/env python3
"""Carries the settings and what the machine learned over a change of the layout of the data flash (storage/FlashMap.h), through the
console of the machine as the bridge gives it (POST /command?c=...): the firmware has no migration.

    python tools/mapping/flash_backup.py save <folder>      BEFORE flashing: the answers of the machine, as text files (a folder
                                                            that already holds a backup is refused)
    (flash the new firmware: its zones take their defaults)
    python tools/mapping/flash_backup.py restore <folder>   AFTER: every value is set again, then read back and compared

What is carried: every line SET of "s" and of "s @<slot>" for each profile (the settings, the stop delays, the losses, the first drop)
and the pressure of the OPV shown by "b". What is only kept as text: the journal (j), the log of the restarts (p), the version (v).
The settings of the water tank (tankfull, tankempty, waterlook) are listed, so carried, only when their sensor is detected: keep it
plugged for both steps.
Not carried: the profile chosen on the machine (turn the encoder), the zero of the pressure when it is not the nominal one (c zero),
and the values a profile does not list (it does not use them). The values are those the console prints (two decimals for the delays).
The machine must be at rest. Standard library only. The bridge: the environment variable BRIDGE (default coffee-screen.local).
"""
import os
import re
import sys
import urllib.parse
import urllib.request

BRIDGE = os.environ.get("BRIDGE", "coffee-screen.local")
UNFINISHED = "nothing was saved, or the restore is not finished nor verified. Run it again"


def whole(name, text):
    """Whether the file of a backup has its last line: a value missing from it would be lost without a word"""
    if name == "s" or name.startswith("s_"):
        return re.search(r"^END$", text, re.M) is not None
    if name == "b":
        return re.search(r"OPV stored (none|[0-9.]+ bar)", text) is not None
    return True


def command(text):
    """The whole answer of the machine. The bridge also gives a cut one, with the status 206: it is refused like no answer."""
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


if __name__ == "__main__":
    if len(sys.argv) != 3 or sys.argv[1] not in ("save", "restore"):
        sys.exit(__doc__)
    (save if sys.argv[1] == "save" else restore)(sys.argv[2])
