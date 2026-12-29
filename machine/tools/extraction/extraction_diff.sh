#!/bin/sh
# Compares ExtractionController of this tree with the one of a commit, on random runs through its public interface: for a refactor
# that must not change what it does.   ./tools/extraction/extraction_diff.sh <commit> [runs, default 3000]
# Both are built for the host with the mock flow sensor of the tests (tools/extraction/extraction_trace.cpp: the runs, and a hash of
# everything the controller shows on every pass, one line per run), then the two lists are compared. "identical" or the first runs
# that differ. The trace must build against both: it uses only what the two interfaces share.
# What it cannot see: the calls made to the real flow sensor (the mock reads no clock), the order of the readings of millis().
set -e
cd "$(dirname "$0")/../.."
[ $# -ge 1 ] || { echo "usage: $0 <commit> [runs]"; exit 2; }
RUNS=${2:-3000}
D=${TMPDIR:-/tmp}/coffee_screen_extraction_diff
rm -rf "$D" && mkdir -p "$D/old" "$D/new"
cp -r src "$D/new/src"
git archive "$1" src | tar -x -C "$D/old"
for v in old new; do
  B="$D/$v"
  cp test/stubs/EEPROM.h "$B/"
  cp test/mock/FlowSensor.h "$B/src/hw/drivers/FlowSensor.h"
  # before a62f91d the sensor gave the age of its volumes: 0, as they are always those of now in the mock
  if grep -q volumeAgeMs "$B/src/core/pump/PumpController.h"; then
    sed -i 's/uint32_t volumeAt() const { return stubNow; }/uint32_t volumeAgeMs() { return 0; }/' "$B/src/hw/drivers/FlowSensor.h"
  fi
  g++ -std=c++11 -w -O1 -DBACKLIGHT_FADE_OUT_MS=0UL -DBACKLIGHT_FADE_IN_MS=0UL -DPRESSURE_SENSOR \
      -I"$B" -Itest/stubs tools/extraction/extraction_trace.cpp test/stubs/ArduinoStubs.cpp \
      "$B/src/core/control/ExtractionController.cpp" "$B/src/core/pump/FlowLimit.cpp" "$B/src/core/boiler/BoilerCooldown.cpp" \
      "$B/src/core/volume/StopDelay.cpp" "$B/src/core/volume/FlowVolume.cpp" "$B/src/core/volume/Scale.cpp" \
      "$B/src/core/volume/ScaleVolume.cpp" "$B/src/core/volume/CupCounter.cpp" "$B/src/common/model/ShotProfile.cpp" \
      "$B/src/core/pump/PressureControl.cpp" "$B/src/core/pump/PressureCalibration.cpp" "$B/src/core/pump/PumpController.cpp" \
      "$B/src/hw/platform/FormatFixed.cpp" -o "$D/$v.exe"
  "$D/$v.exe" 1 "$RUNS" >"$D/$v.txt"
done
if cmp -s "$D/old.txt" "$D/new.txt"; then
  echo "identical on $RUNS runs"
else
  echo "DIFFERENT: the first runs (old, then new)"; diff "$D/old.txt" "$D/new.txt" | head -10; exit 1
fi
