#!/usr/bin/env python3
"""The data flash of the machine, all its 8192 bytes, read into a file and written back, through the bridge (POST /command?c=...).

    python tools/mapping/flash_image.py save <image.bin>     reads the 8 blocks (an existing file is never overwritten)
    python tools/mapping/flash_image.py write <image.bin>    writes the blocks that differ, then reads them back and compares; what was
                                                             there is first kept in <image>.before-<date>.bin

The firmware of the machine gives no raw access: the sketch tools/mapping/flash_image.cpp must run on the R4 meanwhile (env flash_image; the
machine does nothing then: screen off or frozen, heater, pump and valve off). The whole procedure is in docs/DOCUMENTATION.md.
Standard library only. The bridge: the environment variable BRIDGE (default coffee-screen.local).
"""
import binascii
import os
import re
import sys
import time
import urllib.error
import urllib.parse
import urllib.request

BRIDGE = os.environ.get("BRIDGE", "coffee-screen.local")
SIZE = 8192
BLOCK = 1024
PIECE = 16
TRIES = 5


def command(text):
    """The answer of the R4, or "" when none came (the bridge may be busy with a question of its own: the caller asks again)"""
    url = "http://%s/command?c=%s" % (BRIDGE, urllib.parse.quote(text))
    request = urllib.request.Request(url, data=b"", headers={"X-Coffee": "1"}, method="POST")
    try:
        with urllib.request.urlopen(request, timeout=30) as answer:
            return answer.read().decode("ascii", "replace").replace("\r", "")
    except (urllib.error.URLError, OSError):
        return ""


def ask(text, wanted):
    """Sends a line until its answer holds the line wanted (a regular expression). The answers may hold those of other lines too."""
    answer = ""
    for _ in range(TRIES):
        answer = command(text)
        if re.search(wanted, answer, re.M):
            return answer
        if re.search(r"^ERR ", answer, re.M):
            break
        time.sleep(1)
    sys.exit("no good answer to '%s':\n%s" % (text, answer or "(nothing)"))


def check_sketch():
    ask("v", r"^VERSION flash_image$")   # (the firmware of the machine answers another version: nothing is asked of it)


def read_block(block):
    for _ in range(TRIES):
        answer = command("dump %d" % block)
        pieces = dict((int(a, 16), bytes.fromhex(h)) for a, h in re.findall(r"^DATA ([0-9a-f]{4}) ([0-9a-f]{64})$", answer, re.M))
        data = b"".join(pieces.get(block * BLOCK + i, b"") for i in range(0, BLOCK, 32))
        total = re.search(r"^SUM %d ([0-9a-f]{8})$" % block, answer, re.M)
        if total and len(data) == BLOCK and binascii.crc32(data) == int(total.group(1), 16):
            return data
        time.sleep(1)
    sys.exit("the block %d could not be read" % block)


def read_all():
    check_sketch()
    return b"".join(read_block(block) for block in range(SIZE // BLOCK))


def save_as(path, image):
    with open(path, "xb") as out:   # (x: never over an existing file)
        out.write(image)
    print("%s: %d bytes saved, crc32 %08x" % (path, len(image), binascii.crc32(image)))


def save(path):
    if os.path.exists(path):
        sys.exit(path + " exists: it is not overwritten")
    save_as(path, read_all())


def write(path):
    with open(path, "rb") as source:
        image = source.read()
    if len(image) != SIZE:
        sys.exit("%s: %d bytes, an image has %d" % (path, len(image), SIZE))
    now = read_all()
    changed = [b for b in range(SIZE // BLOCK) if now[b * BLOCK:(b + 1) * BLOCK] != image[b * BLOCK:(b + 1) * BLOCK]]
    if changed:   # the only copy of what is about to be overwritten
        save_as("%s.before-%s.bin" % (os.path.splitext(path)[0], time.strftime("%Y%m%d-%H%M%S")), now)
    for block in changed:
        data = image[block * BLOCK:(block + 1) * BLOCK]
        for offset in range(0, BLOCK, PIECE):
            ask("f %03x %s" % (offset, data[offset:offset + PIECE].hex()), r"^OK f %03x$" % offset)
        command("burn %d %08x" % (block, binascii.crc32(data)))   # (asked once: what counts is what is read back, below)
    if read_all() != image:
        sys.exit("DIFFERENT: the data flash is not the image. Do not flash the machine: write it again")
    print("%d block(s) written %s, the data flash is the image (crc32 %08x)" % (len(changed), changed, binascii.crc32(image)))


if __name__ == "__main__":
    if len(sys.argv) != 3 or sys.argv[1] not in ("save", "write"):
        sys.exit(__doc__)
    (save if sys.argv[1] == "save" else write)(sys.argv[2])
