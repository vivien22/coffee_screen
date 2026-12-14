"""Makes the CSV of records/ from the text of the journal (`curl http://coffee-screen.local/journal -o journal.txt`, or `j` on the console).

  python import_journal.py journal.txt 205 206 --date 2026-12-20 --hood closed --tank 21.5 --note "blank shot, 20 min at rest"

One file per curve. What is not known is written as such: never guessed. A record that exists is not overwritten.
"""
import argparse
import os

RECORDS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "records")
# name in the journal -> (column, divider of the integer sent)
COLUMNS = {"in": ("in_ml", 10), "out": ("out_ml", 10), "weight": ("weight_g", 10), "pressure": ("pressure_bar", 10), "pump": ("pump_pct", 1),
           "setpoint": ("pressure_setpoint_bar", 10), "temp": ("temp_c", 10), "heat": ("heat_pct", 1)}


def convert(journal, number, date, hood, tank, note):
    with open(journal, encoding="utf-8") as f:
        lines = [x.strip() for x in f]
    summary = next(x for x in lines if x.startswith("#%d " % number))
    curve = next(x for x in lines if x.startswith("CURVE #%d " % number))
    head, *parts = curve.split(" | ")
    period, count = int(head.split()[2]) / 1000, int(head.split()[4])
    names, values = [], []
    for p in parts:
        name, data = p.split()
        column, divider = COLUMNS[name]                     # an unknown curve stops here: its unit has to be looked up
        data = [int(x) for x in data.split(",")]
        assert len(data) == count, (number, name, len(data), count)
        names.append(column)
        values.append([("%g" if divider == 1 else "%.1f") % (x / divider) for x in data])
    path = os.path.join(RECORDS, "curve_%d.csv" % number)
    with open(path, "x", encoding="utf-8", newline="\n") as f:
        f.write("# journal: %s\n# date: %s\n# hood: %s\n# tank_c: %s\n# note: %s\n" % (summary, date, hood, tank, note))
        f.write("t_s,%s\n" % ",".join(names))
        for i, row in enumerate(zip(*values)):
            f.write("%.1f,%s\n" % ((i + 1) * period, ",".join(row)))
    print(os.path.basename(path), count, "samples", names)


if __name__ == "__main__":
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("journal")
    a.add_argument("numbers", type=int, nargs="+")
    a.add_argument("--date", required=True, help="YYYY-MM-DD, or what is known of it")
    a.add_argument("--hood", choices=("open", "closed", "unknown"), default="unknown")
    a.add_argument("--tank", default="unknown", help="water of the tank, C")
    a.add_argument("--note", default="")
    o = a.parse_args()
    for n in o.numbers:
        convert(o.journal, n, o.date, o.hood, o.tank, o.note)
