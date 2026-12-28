#!/bin/sh
# Draws the screens of the machine with the real display code and saves them as PNG pictures
# (docs/images): ./tools/display/render_screens.sh
# Needs g++ and Python 3 with Pillow. Run it again after a change of the display code.
set -e
cd "$(dirname "$0")/../.."
B=${TMPDIR:-/tmp}/coffee_screen_render
rm -rf "$B" && mkdir -p "$B/raw"
cp -r src "$B/src"
# The Arduino stubs of the tests (their Adafruit_GFX draws into a frame buffer)
g++ -std=c++11 -w -I"$B" -Itest/stubs tools/display/render_screens.cpp test/stubs/ArduinoStubs.cpp \
    "$B/src/user/display/Display.cpp" "$B/src/user/display/DisplayText.cpp" "$B/src/user/display/DisplayIcons.cpp" "$B/src/user/display/DisplayArc.cpp" "$B/src/user/display/DisplayGraph.cpp" \
    "$B/src/user/display/ScreenController.cpp" "$B/src/user/display/ProfileScreen.cpp" "$B/src/user/display/ProgressRing.cpp" "$B/src/user/display/PressureGraph.cpp" "$B/src/user/ui/ParameterEditor.cpp" "$B/src/user/ui/ParameterPanel.cpp" "$B/src/user/display/DigitRoll.cpp" \
    "$B/src/user/display/BacklightFade.cpp" "$B/src/common/model/ShotProfile.cpp" "$B/src/common/model/Settings.cpp" -o "$B/render"
"$B/render" "$B/raw"
mkdir -p docs/images
${PYTHON:-python3 -I} tools/display/to_png.py "$B/raw" docs/images
