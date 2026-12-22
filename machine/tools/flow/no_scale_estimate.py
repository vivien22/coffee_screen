#!/usr/bin/env python3
"""What the cup would have held WITHOUT the scale, for the weighed extractions of a journal that still have their curve.

For each curve it replays the count the firmware uses without the scale (src/core/volume/FlowVolume.h): In - Out since the pressure
reached 1 bar (held one sample, 20 ml at least), less `barloss`, plus the correction of the first drop (volume/FirstDrop.h), and the
stop `flowstop` seconds of flow before the target (volume/StopDelay.h). The weight curve of the same extraction then says what was
in the cup at the moment the pump would have stopped, plus what fell after the real stop.

    python tools/flow/no_scale_estimate.py journal.txt
    curl -s http://coffee-screen.local/journal | python tools/flow/no_scale_estimate.py -

The journal is the answer of the console letter j (the bridge gives it at /journal). The four learned values are those of ONE
profile, as the line `s @<slot>` lists them today: give them with the options. They change after every extraction, so an old
extraction is replayed with the values of today, not with those it had.

Limits: one sample every 500 ms (about 1 g); when the pump would have run longer than it did, the flows of its last 3 s are
carried on (marked "extrapolated").
"""

import argparse
import re
import sys

SAMPLE_S = 0.5                # CURVE_SAMPLE_MS
PUCK_FULL_BAR = 1.0           # Tuning.h
PUCK_FULL_MIN_ML = 20.0
CORRECTION_MAX_ML = 10.0      # FIRST_DROP_CORRECTION_MAX_ML


def read_journal(lines):
    """The targets of the entries and the columns of the curves, by number"""
    targets, curves = {}, {}
    for line in lines:
        entry = re.match(r'#(\d+) \w+.*tgt (\d+)', line)
        if entry:
            targets[int(entry.group(1))] = int(entry.group(2))
        curve = re.match(r'CURVE #(\d+)', line)
        if curve:
            columns = {}
            for part in line.split('|')[1:]:
                name, values = part.strip().split(' ', 1)
                columns.setdefault(name, [float(v) for v in values.split(',')])
            curves[int(curve.group(1))] = columns
    return targets, curves


def cumulated(samples):
    total = [0.0]
    for sample in samples:
        total.append(total[-1] + sample / 10.0)   # tenths of ml or of g per sample
    return total


def at(series, index):
    """The series at a position between two samples"""
    low = int(index)
    high = min(low + 1, len(series) - 1)
    return series[low] + (series[high] - series[low]) * (index - low)


def replay(curve, target, args):
    net = cumulated([i - o for i, o in zip(curve['in'], curve['out'])])
    weight = cumulated(curve['weight'])
    bar = [p / 10.0 for p in curve['pressure']]
    count = len(curve['in'])

    full = next((i for i in range(1, count) if bar[i] >= PUCK_FULL_BAR and bar[i - 1] >= PUCK_FULL_BAR and net[i] >= PUCK_FULL_MIN_ML), None)
    if full is None:
        return None
    rose = full - 1
    real_stop = next((i for i in range(5, count) if curve['pump'][i] == 0), count)

    # The first drop: the learned delay after 1 bar; the cup gains the typical water of that interval less the water of this coffee
    drop = rose + args.dropdelay / SAMPLE_S
    correction = 0.0
    if args.dropdelay > 0 and drop < real_stop:
        correction = max(-CORRECTION_MAX_ML, min(CORRECTION_MAX_ML, args.dropvolume - (at(net, drop) - net[rose])))

    def cup(i):
        return at(net, i) - net[rose] - args.barloss + (correction if i >= drop else 0.0)

    def ahead(i):   # the cup once the water still to come after a stop has fallen
        return cup(i) + (at(net, i) - at(net, i - 1)) / SAMPLE_S * args.flowstop

    stop = next((i for i in range(full + 1, real_stop + 1) if ahead(i) >= target), None)
    after_stop = weight[-1] - at(weight, real_stop)
    note = ''
    if stop is not None:
        if ahead(stop - 1) < target:
            stop = stop - 1 + (target - ahead(stop - 1)) / (ahead(stop) - ahead(stop - 1))
        grams = at(weight, stop) + after_stop
    else:
        net_rate = (at(net, real_stop) - at(net, real_stop - 6)) / 3.0
        weight_rate = (at(weight, real_stop) - at(weight, real_stop - 6)) / 3.0
        extra = (target - ahead(real_stop)) / net_rate
        stop = real_stop + extra / SAMPLE_S
        grams = weight[-1] + weight_rate * extra
        note = 'extrapolated %.1f s at %.1f g/s' % (extra, weight_rate)
    return {'weighed': weight[-1], 'rose': rose * SAMPLE_S, 'correction': correction, 'real_stop': real_stop * SAMPLE_S,
            'stop': stop * SAMPLE_S, 'shown': cup(real_stop), 'grams': grams, 'note': note}


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('journal', help='the text of the journal (the answer of j), or - for the standard input')
    parser.add_argument('--barloss', type=float, default=0.5, help='ml (default: Adaptive on 2026-12-22)')
    parser.add_argument('--dropdelay', type=float, default=10.1, help='s, 0 = not learned')
    parser.add_argument('--dropvolume', type=float, default=10.0, help='ml')
    parser.add_argument('--flowstop', type=float, default=0.38, help='s')
    args = parser.parse_args()

    lines = sys.stdin if args.journal == '-' else open(args.journal, encoding='utf-8', errors='replace')
    targets, curves = read_journal(lines)

    print('   #  target  weighed | 1 bar at  drop corr. | pump stop: real  no scale | count at the real stop | cup without the scale')
    errors = []
    for number in sorted(curves):
        curve = curves[number]
        if number not in targets or 'weight' not in curve or 'pressure' not in curve or sum(curve['weight']) <= 0:
            continue   # not weighed, or without the pressure: nothing to compare
        result = replay(curve, targets[number], args)
        if result is None:
            print('%4d  the pressure never held 1 bar' % number)
            continue
        error = result['grams'] - targets[number]
        errors.append(abs(error))
        print('%4d  %4d    %5.1f g | %6.1f s   %+5.1f ml |      %5.1f s   %5.1f s |               %5.1f ml | %5.1f g (%+.1f)  %s' % (
            number, targets[number], result['weighed'], result['rose'], result['correction'], result['real_stop'], result['stop'],
            result['shown'], result['grams'], error, result['note']))
    if errors:
        print('%d extractions: mean error %.1f g, worst %.1f g' % (len(errors), sum(errors) / len(errors), max(errors)))


if __name__ == '__main__':
    main()
