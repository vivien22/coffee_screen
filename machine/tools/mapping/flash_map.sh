#!/bin/sh
# The picture of the data flash (EEPROM) of the R4: docs/flash_map.html, to open in a browser. The addresses come from the firmware itself:
# test/test_flash_map.cpp saves every value and looks at the bytes it touched.
#   ./tools/mapping/flash_map.sh    writes the page only when the map (or the look, tools/mapping/flash_map_template.html) changed
# test/run.sh fails when the committed page is not up to date.
cd "$(dirname "$0")/../.." || exit 1
# A build folder of its own: test/run.sh empties the one it uses, and another session may be running the tests
TMPDIR=$(mktemp -d) || exit 1
export TMPDIR
trap 'rm -rf "$TMPDIR"' EXIT
PAGE=docs/flash_map.html

# Its status is not looked at: it fails when the page is out of date, which is what is repaired here
./test/run.sh test_flash_map >"$TMPDIR/log" 2>&1
EXE=$(echo "$TMPDIR"/coffee_screen_test_*)/made/test_flash_map   # (its folder is named after the worktree; the only one here)
if ! "$EXE" --page tools/mapping/flash_map_template.html >"$TMPDIR/raw"; then
  echo "FAIL: the map is not valid, $PAGE is left as it was"
  head -20 "$TMPDIR/raw"
  exit 1
fi
tr -d '\r' <"$TMPDIR/raw" >"$TMPDIR/new"

if [ -f "$PAGE" ] && tr -d '\r' <"$PAGE" | cmp -s - "$TMPDIR/new"; then
  echo "$PAGE is up to date"
else
  cp "$TMPDIR/new" "$PAGE" && echo "$PAGE written: commit it"
fi
