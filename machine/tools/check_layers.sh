#!/bin/sh
# The folders of src/ are the layers of the firmware (core/, user/, hw/ and common/ only group them: the layer is the folder under them): this check reads every #include "..." of src/ (and of the sketch), finds the
# folder of the file that includes and of the file included, and fails with one line per include the table below does not allow:
#   src/user/ui/ScreenFeed.h:12: ui/ must not include control/ (control/ExtractionController.h)
# Run it from anywhere: ./tools/check_layers.sh   (POSIX sh, find, grep and awk: nothing to install; tools/check.sh and the CI run it)
#
# To add a dependency between two folders, change the table, and say why on its line. Do not add to the exceptions: that list is
# a debt (an include that broke the table on the day the table was written) and can only shrink. An exception that is no longer needed fails the
# check until its line is removed.
cd "$(dirname "$0")/.." || exit 1

# folder: the folders it may include (its own files are always allowed)   # why
ALLOWED='
config:                                                               # the constants: the bottom, they include nothing
src:                                                                  # the files directly in src/ (Version.h): no folder
model:    config                                                      # plain data shared by every layer: knows nobody
platform: config                                                      # what is specific to the board
drivers:  config platform                                             # one sensor or actuator each, on the board
pump:     config model platform drivers                               # a regulation: pure logic over the drivers, knows no other regulation
boiler:   config model platform drivers                               # the same
volume:   config model platform drivers                               # the same
storage:  config model platform                                       # the data flash: what is kept, not who decides it
control:  config model platform drivers pump boiler volume storage    # the extraction, the modes, the learning, MachineControl that owns them: never the user side
display:  config model platform                                       # drawing: shows plain data, decides nothing (platform: the lock of the SPI bus the screen shares with the probe)
ui:       config model drivers display                                # the user side: its buttons and its screen; asks through model/MachineRequests.h
console:  config model platform drivers storage src                   # the serial line: reads the snapshot, asks through model/ConsoleRequests.h (drivers: the encoder counters of e)
link:     config model platform storage console src                   # the ESP32 only: the scale and the network, in tasks of their own. NEVER control nor ui: it gets what the application gives it (model/MachineLink.h) and touches nothing of the machine
app:      model platform storage control ui console                   # the composition: owns the control, the interface and the console, orders the pass; touches no module of the control
sketch:   config platform storage app link                                    # coffee_screen.ino: setup() and loop(); on the ESP32 it gives the link and the profiles (storage/ProfileFilesXiao.h) to the application
'

# The includes of today that break the table: "includer -> included" (paths from src/), each under the line that says what removes it.
EXCEPTIONS='
'

{
  echo "@table";      echo "$ALLOWED"
  echo "@exceptions"; echo "$EXCEPTIONS"
  echo "@files";      find src -type f \( -name '*.h' -o -name '*.cpp' \)
  echo "@includes";   find src coffee_screen.ino -type f \( -name '*.h' -o -name '*.cpp' -o -name '*.ino' \) \
                        -exec grep -n '^[[:space:]]*#[[:space:]]*include[[:space:]]*"' /dev/null {} +
} | awk '
  # the folder of a path from machine/: src/user/ui/X.h -> ui, src/Version.h -> src, coffee_screen.ino -> sketch
  function folderOf(path,    parts, n) {
    n = split(path, parts, "/")
    if (parts[1] != "src") return "sketch"
    if (n == 2) return "src"
    # core/, user/, hw/ and common/ only group the layers: the layer is the folder under them (app/ and console/ stand alone)
    if (parts[2] ~ /^(core|user|hw|common)$/ && n > 3) return parts[3]
    return parts[2]
  }

  # "src/user/ui" + "../model/Settings.h" -> "src/common/model/Settings.h"
  function resolve(dir, include,    parts, n, i, out, depth, result) {
    n = split(dir "/" include, parts, "/")
    depth = 0
    for (i = 1; i <= n; i++) {
      if (parts[i] == "." || parts[i] == "") continue
      if (parts[i] == "..") { if (depth > 0) depth--; continue }
      out[++depth] = parts[i]
    }
    result = out[1]
    for (i = 2; i <= depth; i++) result = result "/" out[i]
    return result
  }

  function violation(text) { print text; failures++ }

  { sub(/\r$/, "") }
  /^@/ { section = $0; next }

  section == "@table" {
    sub(/#.*/, "")
    if ($0 !~ /:/) next
    folder = $1; sub(/:$/, "", folder)
    known[folder] = 1
    order[++folderCount] = folder
    for (i = 2; i <= NF; i++) { allowed[folder, $i] = 1; needs[folder] = needs[folder] " " $i }
    next
  }

  section == "@exceptions" {
    if ($0 ~ /^#/ || NF == 0) next
    excepted[$1 " -> " $3] = 1
    next
  }

  section == "@files" { exists[$0] = 1; next }

  section == "@includes" {
    # src/user/ui/ScreenFeed.h:12:#include "../model/MachineSnapshot.h"   // a comment
    file = $0; sub(/:.*/, "", file); sub(/^\.\//, "", file)
    line = $0; sub(/^[^:]*:/, "", line); sub(/:.*/, "", line)
    include = $0; sub(/^[^"]*"/, "", include); sub(/".*/, "", include)

    dir = file
    if (dir ~ /\//) sub(/\/[^\/]*$/, "", dir); else dir = "."
    target = resolve(dir, include)
    if (!(target in exists)) next                  # a library, or a generated file that is not there (version_generated.h)

    from = folderOf(file); to = folderOf(target)
    checked++
    if (!(from in known)) { violation(file ":" line ": the folder " from "/ is not in the table of tools/check_layers.sh"); next }
    if (from == to || (from, to) in allowed) next

    short = file; sub(/^src\//, "", short)
    shortTarget = target; sub(/^src\//, "", shortTarget)
    key = short " -> " shortTarget
    if (key in excepted) { used[key] = 1; next }
    violation(file ":" line ": " from "/ must not include " to "/ (" shortTarget ")")
  }

  END {
    # a folder named in a list must have its own line (a typing error would allow nothing and say nothing)
    for (i = 1; i <= folderCount; i++) {
      n = split(needs[order[i]], names, " ")
      for (j = 1; j <= n; j++)
        if (!(names[j] in known)) violation("tools/check_layers.sh: " order[i] "/ may include " names[j] "/, which has no line in the table")
    }

    # the table itself has no cycle: a folder is placed once every folder it may include is placed; what is left turns in a circle
    placedCount = 0
    do {
      progress = 0
      for (i = 1; i <= folderCount; i++) {
        folder = order[i]
        if (folder in placed) continue
        n = split(needs[folder], names, " ")
        ready = 1
        for (j = 1; j <= n; j++) if (!(names[j] in placed)) ready = 0
        if (ready) { placed[folder] = 1; placedCount++; progress = 1 }
      }
    } while (progress)
    for (i = 1; i <= folderCount; i++)
      if (!(order[i] in placed)) violation("tools/check_layers.sh: the table has a cycle through " order[i] "/ (or under it)")

    # the debt can only shrink
    exceptionCount = 0
    for (key in excepted) {
      exceptionCount++
      if (!(key in used)) violation("tools/check_layers.sh: the exception \"" key "\" is no longer needed: remove its line")
    }

    if (checked == 0) violation("tools/check_layers.sh: no include found (run from machine/, with src/ in it)")
    if (failures) exit 1
    print "layers: " checked " includes between the files of src/ follow the table (" exceptionCount " known exceptions)"
  }
'
