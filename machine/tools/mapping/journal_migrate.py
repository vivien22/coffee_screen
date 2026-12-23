#!/usr/bin/env python3
"""Converts an image of the data flash (tools/mapping/flash_image.py save) from the journal of 50 entries of 19 bytes to the one of 49
entries of 20 bytes (2026-12-23: the cup in tenths, src/core/storage/Journal.h).

    python tools/mapping/journal_migrate.py <old.bin> <new.bin>

The bytes that change are 24 .. 1004: the next slot and the entries. The cup is multiplied by ten, the other fields are copied, the
oldest entry goes when the journal is full, the others are written from the slot 0 in their order. The curves are found by the number of
their entry, not by its slot: they are left as they are, like everything else. An image that is not in the old layout is refused, and
nothing is written.
"""
import os
import sys

SIZE = 8192
NEXT = 24                     # the next slot, then the entries
OLD_COUNT, OLD_SIZE = 50, 19
NEW_COUNT, NEW_SIZE = 49, 20
CUP = 14                      # the byte of the cup in both layouts: 1 byte (ml), then 2 (tenths, the low byte first)
BLANK = 0xFF


def entries(image, count, size):
    """The entries from the newest one back, as the firmware reads them: up to the first that is not one (reason 1..7)"""
    after = image[NEXT] if image[NEXT] < count else 0
    found = []
    for age in range(count):
        start = NEXT + 1 + (after - 1 - age) % count * size
        entry = image[start:start + size]
        if not 1 <= entry[1] <= 7 or (found and entry[0] != (found[-1][0] - 1) % 256):   # (its number: one less than the next one)
            break
        found.append(entry)
    return found


def whole(image, count, size):
    """The entries if the journal has this layout: numbers in a row, and every other slot blank. None if not."""
    found = entries(image, count, size)
    area = image[NEXT + 1:NEXT + 1 + count * size]
    after = image[NEXT]
    if not found or after >= count:
        return None
    kept = {(after - 1 - age) % count for age in range(len(found))}
    for slot in range(count):
        if slot not in kept and any(byte != BLANK for byte in area[slot * size:(slot + 1) * size]):
            return None
    return found


def convert(image):
    """The new image, and the entries kept. ValueError: this image is not to be converted."""
    if len(image) != SIZE:
        raise ValueError("%d bytes: an image of the data flash has %d" % (len(image), SIZE))
    old = whole(image, OLD_COUNT, OLD_SIZE)
    new = whole(image, NEW_COUNT, NEW_SIZE)
    # (one old entry alone also reads as a new one, but for its last byte, a temperature: the blank byte after the old entry)
    if new and all(entry[NEW_SIZE - 1] != BLANK for entry in new):
        raise ValueError("already converted: %d entries of %d bytes" % (len(new), NEW_SIZE))
    if not old:
        raise ValueError("no journal of %d entries of %d bytes in it" % (OLD_COUNT, OLD_SIZE))

    kept = old[:NEW_COUNT][::-1]   # the oldest first
    area = bytearray([BLANK]) * (NEW_COUNT * NEW_SIZE)
    for slot, entry in enumerate(kept):
        area[slot * NEW_SIZE:(slot + 1) * NEW_SIZE] = entry[:CUP] + (entry[CUP] * 10).to_bytes(2, "little") + entry[CUP + 1:]
    out = bytearray(image)
    out[NEXT] = len(kept) % NEW_COUNT
    out[NEXT + 1:NEXT + 1 + len(area)] = area
    return bytes(out), kept, len(old) - len(kept)


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    source, target = sys.argv[1:]
    if os.path.exists(target):
        sys.exit(target + " exists: it is not overwritten")
    with open(source, "rb") as file:
        image = file.read()
    try:
        converted, kept, dropped = convert(image)
    except ValueError as error:
        sys.exit("REFUSED, nothing written: %s" % error)
    with open(target, "wb") as file:
        file.write(converted)
    print("%s: %d entries, #%d to #%d%s" % (target, len(kept), kept[0][0], kept[-1][0], ", the oldest one dropped" if dropped else ""))


if __name__ == "__main__":
    main()
