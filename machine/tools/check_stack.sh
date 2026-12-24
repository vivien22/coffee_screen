#!/bin/sh
# The stack frame of every function of the firmware (src/ and the sketch, not the libraries): fails when one is over the limit.
# Nothing on the board stops a stack that grows too far (docs/DECISIONS.md, 2026-12-24): a large local array must be seen here, at the build.
#   ok:    stack frames: largest 1424 B (drawPressureGraph), limit 512 B (6 known over it)
#   fails: DisplayText.cpp:150: putText has a frame of 700 B, its ceiling is 672 B
# Run it after a build of the firmware (tools/check_flash.sh): ./tools/check_stack.sh   (POSIX sh, find and awk: nothing to install;
# tools/check.sh and the CI run it). It builds nothing: it reads the .su files that -fstack-usage (platformio.ini) makes the compiler
# write beside each object. A frame is what ONE function takes, with what the compiler put inline in it, without what it calls.
#   PIO_ENV   PlatformIO environment (default: nano_r4, the machine)
cd "$(dirname "$0")/.." || exit 1
BUILD=.pio/build/${PIO_ENV:-nano_r4}/src

# Bytes, for every function that is not in the list below
LIMIT=512

# The functions known to be over the limit, each with its own ceiling: its size on the day it was written here, so that it cannot grow
# either. A line that is no longer needed fails the check until it is removed. Make a frame smaller rather than adding a line.
# file: function   ceiling   # why
KNOWN='
DisplayGraph.cpp: drawPressureGraph                        1424   # how much the line covers each pixel of a strip (36 x 23 B), the columns, the colors
DisplayText.cpp: putText                                    672   # one row of the longest text (184 px), as levels then as colors
MachineControl.cpp: MachineControl::startExtraction         560   # a whole ShotProfile (520 B), made for "Manual" and "Time"
ExtractionController.cpp: ExtractionController::start       552   # a whole ShotProfile, made with the settings of the menu
Settings.cpp: usesFirstDrop                                 544   # the same
ConsoleCommands.cpp: ConsoleCommands::handleSettingsLine    536   # copies of the settings, each with the values of every profile
'

{
  echo "@known";   echo "$KNOWN"
  echo "@sources"; find src coffee_screen.ino -type f \( -name '*.h' -o -name '*.cpp' -o -name '*.ino' \)
  echo "@frames"
  # The .su of the sources there are (a file removed from src/ may have left its own in the build folder)
  find src coffee_screen.ino -type f \( -name '*.cpp' -o -name '*.ino' \) | {
    files=
    while read -r source; do
      case $source in *.ino) su=$BUILD/$source.cpp.su ;; *) su=$BUILD/$source.su ;; esac
      if [ -f "$su" ]; then files="$files $su"; else echo "@missing $source"; fi
    done
    # shellcheck disable=SC2086
    [ -n "$files" ] && cat $files   # one cat for all of them: a process for each file is slow on Windows
  }
} | awk -v limit="$LIMIT" '
  function violation(text) { print text; failures++ }

  { sub(/\r$/, "") }
  /^@missing/ { violation($2 ": no .su file in the build folder: build the firmware first (pio run), with -fstack-usage"); next }
  /^@/ { section = $0; next }

  section == "@known" {
    sub(/#.*/, "")
    if (NF == 0) next
    file = $1; sub(/:$/, "", file)
    ceiling[file ": " $2] = $3
    next
  }

  section == "@sources" { sub(/.*\//, ""); ours[$0] = 1; next }

  # DisplayText.cpp:150:6:void putText(const GFXfont*, int16_t, int16_t, uint16_t, Text)<tab>672<tab>static
  section == "@frames" {
    split($0, field, "\t")
    split(field[1], place, ":")
    file = place[1]
    if (!(file in ours)) next                      # an inline function of a header of the core or of a library

    name = field[1]; sub(/^[^:]*:[0-9]+:[0-9]+:/, "", name)
    gsub(/\(anonymous namespace\)/, "anonymous", name)
    lambda = (name ~ /<lambda/) ? "::<lambda>" : ""
    if (name !~ /operator\(\)/) sub(/\(.*/, "", name)   # without the parameters...
    sub(/.* /, "", name)                                # ...and the type
    name = name lambda
    key = file ": " name
    where = file ":" place[2] ": " name
    size = field[2] + 0

    # "dynamic,bounded": the size given is the largest there can be, counted as any other. "dynamic" alone (alloca(), an array whose
    # length is a variable): nobody knows how far it goes, never allowed
    if (field[3] == "dynamic") violation(where " has a frame without a known limit (alloca() or an array of a variable length)")

    count++
    if (size > largest) { largest = size; largestName = name }
    if (size > seen[key]) seen[key] = size
    if (key in ceiling) {
      if (size > ceiling[key]) violation(where " has a frame of " size " B, its ceiling is " ceiling[key] " B")
    } else if (size > limit) {
      violation(where " has a frame of " size " B, the limit is " limit " B")
    }
  }

  END {
    for (key in ceiling) {
      known++
      if (seen[key] <= limit) violation("tools/check_stack.sh: \"" key "\" is no longer over the limit (or no longer exists): remove its line")
    }
    if (count == 0) violation("tools/check_stack.sh: no frame found")
    if (failures) exit 1
    print "stack frames: largest " largest " B (" largestName "), limit " limit " B (" known " known over it)"
  }
'
