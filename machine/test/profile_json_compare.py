#!/usr/bin/env python3
"""The profile reader of the ESP32 (src/common/model/ProfileReader.h) against tools/profile_to_header.py: the same profiles are given to both.

    python3 test/profile_json_compare.py <the test_profile_json that was built> <a folder for the cases>     (test/run.sh does it)

What one takes the other takes, with the SAME profile (every field, every float to the bit); what one refuses the other refuses. The reader is
stricter in a few cases only, all in stricter() below; a difference that is not there is a failure. The cases:
  - those of web/test_profile_editor.js (needs node);
  - the files of docs/profiles, and those of a GaggiMate if GAGGIMATE is the folder of a clone of its repository (as they are, then with
    what a file must have here: a slot, an id, a short name);
  - every value of these files removed, or replaced by each value of a list (wrong types, limits);
  - profiles made at random from good and bad pieces, always the same ones, for the rules that look at several phases;
  - texts that are not good JSON; every character the converter turns into ASCII.
"""
import contextlib
import copy
import glob
import io
import json
import os
import random
import re
import struct
import subprocess
import sys
import unicodedata

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "../tools"))
import profile_to_header as converter  # noqa: E402

FOLDER = os.path.join(HERE, "../docs/profiles")
AUTO = "current_auto.json"
cases = []   # (what it is, bytes of the file)


def add(what, profile):
    cases.append((what, profile if isinstance(profile, bytes) else json.dumps(profile, ensure_ascii=False).encode("utf-8", "surrogatepass")))


def file_bytes(path):
    with open(path, "rb") as handle:
        return handle.read()


# ---- the converter, as it runs: with current_auto.json (unless it is what is tried), its files being read from the memory

AUTO_TEXT = file_bytes(os.path.join(FOLDER, AUTO))
texts = {}
converter.open = lambda path, encoding: io.TextIOWrapper(io.BytesIO(texts[path]), encoding=encoding)


convert_file, auto_rows = converter.convert_file, []


def convert_once(path):
    """current_auto.json is the same at every case"""
    if path != AUTO:
        return convert_file(path)
    if not auto_rows:
        auto_rows.append(convert_file(path))
    return auto_rows[0]


converter.convert_file = convert_once


def float_bits(match):
    try:
        return "#" + struct.pack(">f", float(match.group(1))).hex()
    except OverflowError:
        return "#overflow"


def converted(text):
    """The row of Profiles.h, its floats as their bits, or None and the message"""
    texts.update({AUTO: AUTO_TEXT, "trial.json": text})
    try:
        is_auto = json.loads(text.decode("utf-8")).get("id") == "current_auto"
    except (ValueError, AttributeError, RecursionError):
        is_auto = False
    out = io.StringIO()
    try:
        with contextlib.redirect_stdout(out):
            converter.main(["trial.json"] if is_auto else [AUTO, "trial.json"])
    except (ValueError, KeyError, OverflowError, RecursionError) as error:
        return None, f"{type(error).__name__}: {error}"
    row = re.search(r"// trial\.json\nstatic const ShotProfile \w+ = \{\n  (.*?)\n  \}\n\};\n", out.getvalue(), re.S).group(1)
    row = row.replace("\n    {", "{", 1).replace(",\n    {", ",{")
    return re.sub(r"(?<=[ {])(-?[\d.]+(?:e[-+]?\d+)?)f", float_bits, row) + "}", ""


# ---- what the reader refuses and the converter takes, on purpose (the header of ProfileReader.h)

def stricter(text, row):
    def not_json(word):
        raise ValueError(word)
    try:
        profile = json.loads(text.decode("utf-8"), parse_constant=not_json)
    except ValueError:
        return True   # NaN, Infinity
    names = [(profile["label"], 63)] + [(phase["name"], 47) for phase in profile["phases"]]
    if any(len(converter.ascii_text(name)) > longest or re.search(r"[\x00-\x1f\x7f]", name) for name, longest in names):
        return True
    depth = deepest = 0
    for character in re.sub(r'"(?:[^"\\]|\\.)*"', "", text.decode("utf-8")):
        depth += (character in "[{") - (character in "]}")
        deepest = max(deepest, depth)
    return "#overflow" in row or len(str(profile.get("id") or "")) > 31 or deepest > 16 or len(text) > 16384


# ---- the cases

def paths(value, start=()):
    """The path of every value of a JSON"""
    for key in (value if isinstance(value, dict) else range(len(value)) if isinstance(value, list) else ()):
        yield start + (key,)
        yield from paths(value[key], start + (key,))


def changed(profile, path, value=None, remove=False):
    result = copy.copy(profile)   # (only what is on the path is copied: 19000 cases, each written as text at once)
    place = result
    for key in path[:-1]:
        place[key] = copy.copy(place[key])
        place = place[key]
    if remove:
        del place[path[-1]]
    else:
        place[path[-1]] = value
    return result


VALUES = [None, True, False, 0, 1, -1, -0.0, 2, 5, 8, 8.0, 9, 11, 11.1, 12, 0.1, 7.5, 100, 101, 600, 601, 1e39, 1e-60, 10**30, "", "1", "gte", "time", "pumped",
          "flow", "pressure", "current_auto", "a\nb", "é", "Twelve chars", "a" * 48, "a" * 64, [], {}, [1], [[]], {"a": 1}, {"type": "resistance"}]

PUMPS = [0, 50, 100, {"target": "pressure", "pressure": 9}, {"target": "pressure", "pressure": 6.1, "flow": 2.3}, {"target": "flow", "flow": 2.2},
         {"target": "flow", "flow": -1}, {"target": "flow", "flow": -1.0, "pressure": 9}, {"target": "constant-flow", "flow": 3}, {"target": "pressure", "flow": -1}]
TRANSITIONS = [None, {}, {"type": "linear", "duration": 3}] + [
    {"type": kind, "target": over, "duration": duration, "adaptive": adaptive}
    for kind in ("instant", "linear", "ease-in-out") for over in ("time", "volumetric", "pumped") for duration in (0, 1e-60, 10) for adaptive in (True, False)]
TARGETS = [{"type": "pumped", "operator": "gte", "value": 30}, {"type": "volumetric", "operator": "gte", "value": 40}, {"type": "flow", "operator": "lte", "value": 0.3},
           {"type": "pressure", "operator": "gte", "value": 8.6}, {"type": "resistance"}, {"type": "resistance", "operator": "gte", "value": 0}]


def random_profile(pick):
    phases = []
    for _ in range(pick.choice((1, 2, 2, 3, 3, 4, 9))):
        phase = {"name": "a", "phase": pick.choice(("preinfusion", "brew")), "valve": pick.choice((0, 1)), "duration": pick.choice((0, 5, 30)), "pump": pick.choice(PUMPS),
                 "targets": pick.sample(TARGETS, pick.choice((0, 0, 1, 1, 2)))}
        transition = pick.choice(TRANSITIONS)
        if transition is not None:
            phase["transition"] = transition
        if pick.random() < 0.1:
            phase["adjustable"] = pick.random() < 0.7
        if pick.random() < 0.2:
            del phase["duration"]
        phases.append(phase)
    profile = {"id": "trial", "slot": 8, "label": "Trial", "menu": pick.random() < 0.15, "phases": phases}
    if pick.random() < 0.05:
        profile["utility"] = True
        profile["temperature"] = pick.choice((0, 0.0, 93, "0", None))
    return profile


def make_cases(folder):
    known = {}   # case -> what web/test_profile_editor.js says of it
    try:
        run = subprocess.run(["node", os.path.join(HERE, "profile_editor_cases.js")], capture_output=True, encoding="utf-8")
        if run.returncode != 0:
            sys.exit("FAIL: " + run.stderr)
        for case in json.loads(run.stdout):
            known[len(cases)] = case["taken"]
            add("page: " + case["name"], case["text"].encode("utf-8"))
    except FileNotFoundError:
        print("skip profile cases of web/test_profile_editor.js: no node")

    profiles = {}
    for path in sorted(glob.glob(os.path.join(FOLDER, "*.json"))):
        name = os.path.basename(path)
        known[len(cases)] = True
        add(name, file_bytes(path))
        profiles[name] = json.loads(file_bytes(path).decode("utf-8"))

    clone = os.environ.get("GAGGIMATE")
    foreign = {}
    if clone:
        for path in sorted(glob.glob(os.path.join(clone, "data/p/*.json"))):
            foreign[os.path.basename(path)] = json.loads(file_bytes(path).decode("utf-8"))
        with open(os.path.join(clone, "web/src/mocks/profiles.json"), encoding="utf-8") as handle:
            foreign.update({f"mock {i}": profile for i, profile in enumerate(json.load(handle))})
        if not foreign:
            sys.exit(f"FAIL: no profile of a GaggiMate in {clone}")
        for name, profile in foreign.items():
            add("GaggiMate, as it is: " + name, profile)
            ready = dict(profile, id="trial", slot=8, shortName="Trial")
            add("GaggiMate, made ready: " + name, ready)
            profiles["GaggiMate " + name] = ready
    else:
        print("the profiles of a GaggiMate are not compared (GAGGIMATE=<a clone of its repository>)")

    for name, profile in profiles.items():
        for path in paths(profile):
            if str(path[-1]).startswith("_") or path[-1] in ("description", "temperature", "type") and len(path) in (1, 3) and path[0] != "targets":
                continue   # nothing reads them
            add(f"{name}: {path} removed", changed(profile, path, remove=True))
            for value in VALUES:
                add(f"{name}: {path} = {value!r}", changed(profile, path, value))
        for key, where in (("menu", ()), ("utility", ()), ("shortName", ()), ("adjustable", ("phases", 0)), ("transition", ("phases", 0))):
            for value in VALUES:
                add(f"{name}: {where} {key} = {value!r}", changed(profile, where + (key,), value))

    pick = random.Random(261228)
    for number in range(8000):
        add(f"random {number}", random_profile(pick))

    good = json.dumps(random_profile(random.Random(3)) | {"menu": False, "phases": [{"name": "a", "phase": "brew", "valve": 1, "pump": 100}]})
    for number in range(len(good) + 1):
        add(f"cut at {number}", good[:number].encode())
    for raw in (b"NaN", b"-Infinity", b"1e999", b"01", b"1.", b"+1", b"'a'", b"tru", b'"\xc3"', b'"\xed\xa0\x80"', b'"\\ud800"', b'"\\ud83d\\ude00"', b'"\\x"', b'"\t"',
                b'"\xf4\x90\x80\x80"', b"[1,]", b"{,}", b"1" * 400, b"8 /* a */", b"[" * 15 + b"]" * 15, b"[" * 16 + b"]" * 16, b'"\\u0000"', b"8, \"slot\": 7"):
        for key in ("slot", "label", "_note", "menu"):
            add(f"{key} = {raw!r}", re.sub(b'"%s": [^,]*' % key.encode(), lambda _: b'"%s": %s' % (key.encode(), raw), good.encode())
                if key != "_note" else good.replace("{", '{"_note": ', 1).encode().replace(b'"_note": ', b'"_note": ' + raw + b", ", 1))
    add("a byte order mark", b"\xef\xbb\xbf" + good.encode())
    add("a last zero", good.encode() + b"\0")
    add("spaces", b"\r\n\t " + good.encode() + b" \r\n\t")
    add("another space", b"\x0c" + good.encode())

    # the characters: those that leave something, a few of the others beside them. New ones come with each version of Unicode: only those that
    # both this Python and the table of the reader know are compared, so that a newer Python does not fail for a character of its own
    with open(os.path.join(HERE, "../src/common/model/AsciiFoldTable.h"), encoding="ascii") as handle:
        table = handle.read()
    version = [int(part) for part in re.search(r"Unicode ([0-9.]+)\)", table).group(1).split(".")]
    newer = [int(part) for part in unicodedata.unidata_version.split(".")] > version
    ones, several = table.split("ASCII_FOLD_SEVERAL[]")
    in_table = {int(value, 16) >> 8 for value in re.findall(r"0x([0-9A-F]+)", ones)} | {int(value, 16) for value in re.findall(r"0x([0-9A-F]+)", several)}

    def leaves(code):
        return bool(unicodedata.normalize("NFKD", chr(code)).encode("ascii", "ignore"))

    def compared(code):
        if 0xD800 <= code < 0xE000 or unicodedata.category(chr(code)) == "Cn":
            return False
        return not newer or code in in_table or not leaves(code)

    kept = [code for code in range(0x80, 0x110000) if compared(code) and leaves(code)]
    if len(kept) < 2000:
        raise SystemExit(f"FAIL: only {len(kept)} characters to compare, the table was not read")
    for first in range(0, len(kept), 10):
        text = "".join(chr(code) + chr(code + 1 if compared(code + 1) else 0xE000) for code in kept[first:first + 10])
        add(f"the characters from U+{ord(text[0]):04X}", json.loads(good) | {"label": text, "shortName": "a"})
    return known


def main(program, folder):
    known = make_cases(folder)
    os.makedirs(folder, exist_ok=True)
    path = os.path.join(folder, "cases")
    with open(path, "wb") as handle:
        for _, text in cases:
            handle.write(b"%d\n" % len(text) + text)
    # the reader answers them all while the converter does the same
    with open(os.path.join(folder, "answers"), "w+", encoding="ascii") as said:
        run = subprocess.Popen([program, "--answers", path], stdout=said, stderr=subprocess.DEVNULL)
        rows = [converted(text) for _, text in cases]
        run.wait()
        said.seek(0)
        answers = said.read().splitlines()
    problems = [] if run.returncode == 0 and len(answers) == len(cases) else [f"the reader stopped: exit {run.returncode}, {len(answers)} answers of {len(cases)}"]
    count = {"taken": 0, "refused": 0, "stricter": 0}
    for number, ((what, text), answer, (row, message)) in enumerate(zip(cases, answers, rows)):
        if number in known and known[number] != (row is not None):
            problems.append(f"{what}: {message or 'taken'} by the converter")
        if row is None:
            count["refused"] += 1
            if not answer.startswith("REFUSED "):
                problems.append(f"{what}: refused by the converter ({message}), {answer[:200]}")
        elif stricter(text, row):
            count["stricter"] += 1
            if not answer.startswith("REFUSED "):
                problems.append(f"{what}: to be refused, {answer[:200]}")
        else:
            count["taken"] += 1
            if answer != "TAKEN " + row:
                problems.append(f"{what}:\n  converter {row}\n  reader    {answer}")
    for problem in problems[:10]:
        print("FAIL " + problem[:1500])
    if problems:
        sys.exit(f"FAIL: {len(problems)} differences with profile_to_header.py")
    print(f"profile_json_compare: the same as profile_to_header.py ({count['taken']} taken, {count['refused']} refused, {count['stricter']} refused by the reader only)")


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
