#!/usr/bin/env python3
"""The file of a curve of the ESP32 (src/core/storage/CurveFile.h) as a table.

  curl -o 12.bin "http://coffee-screen-esp32.local/curve?n=12"
  python3 curve_file.py 12.bin > 12.csv      (the date of the coffee is said beside) a line per 50 ms; a value that is not measured then, or that did not exist, is empty
"""
import struct
import sys
import time
import zlib

NAMES = {1: "bar", 2: "pump_percent", 3: "in_ml", 4: "out_ml", 5: "grams", 6: "setpoint_bar", 7: "celsius", 8: "heater_percent"}


def read_curve(data):
    """{name: (period in ms, [value or None])}, the number of the coffee under "number", its date under "start" (seconds since 1970, 0: not known). ValueError: not a whole curve of a known version"""
    if len(data) < 24 or data[:4] != b"CRV1" or struct.unpack_from("<I", data, 8)[0] != len(data) or struct.unpack_from("<I", data, 4)[0] != zlib.crc32(data[8:]):
        raise ValueError("not a curve, or damaged")
    if data[12] != 1:
        raise ValueError("a curve of the version %d, unknown here" % data[12])
    curve, at = {"number": data[13], "start": struct.unpack_from("<I", data, 20)[0]}, 24 + 10 * data[14]
    for i in range(data[14]):
        name, kind, divisor, period, count, none = struct.unpack_from("<BBHHHH", data, 24 + 10 * i)
        raw = struct.unpack_from("<%d%s" % (count, "B" if kind & 15 == 1 else "H"), data, at)
        at += count * (kind & 15)
        curve[NAMES.get(name, "series_%d" % name)] = (period, [
            None if v == none else (v - 0x10000 if kind & 16 and v > 0x7FFF else v) / divisor for v in raw])
    return curve


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    with open(sys.argv[1], "rb") as file:
        series = read_curve(file.read())
    number, start = series.pop("number"), series.pop("start")
    print("#%d, %s" % (number, time.strftime("%Y-%m-%d %H:%M:%S", time.localtime(start)) if start else "date not known"), file=sys.stderr)
    step = min(period for period, _ in series.values())
    print(",".join(["ms"] + list(series)))
    for ms in range(step, max(period * len(values) for period, values in series.values()) + 1, step):
        cells = [values[ms // period - 1] if ms % period == 0 and ms // period <= len(values) else None for period, values in series.values()]
        print(",".join([str(ms)] + ["" if v is None else "%g" % v for v in cells]))
