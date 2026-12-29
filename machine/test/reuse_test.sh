#!/bin/sh
# Is test/run.sh ever satisfied with a program of its last run that is no longer the one of the sources? ./test/reuse_test.sh
# In a copy of machine/, with a small test of its own: after each change the program must be built again, and what the change breaks must be seen.
set -e
cd "$(dirname "$0")/../.."
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$WORK/tmp" "$WORK/machine/docs" "$WORK/bridge/src/bridge"
cp -r machine/src machine/test machine/tools "$WORK/machine/"
cp -r machine/docs/profiles "$WORK/machine/docs/"
cp bridge/src/bridge/*.h "$WORK/bridge/src/bridge/" && rm -f "$WORK/bridge/src/bridge/wifi_secrets.h"
cd "$WORK/machine"
export TMPDIR="$WORK/tmp"
status=0
bad() { echo "FAIL line $1: $2"; sed 's/^/    /' "$WORK/out" | tail -5; status=1; }
run() { code=0; timeout 120 sh test/run.sh "$@" test_link_reuse >"$WORK/out" 2>&1 || code=$?; }
# expect <line> <exit status> <what the output must say> <what was done>
expect() { [ $code = "$2" ] && grep -q "$3" "$WORK/out" || bad "$1" "$4"; }

# the test: a header of the stubs, one of the sources read by an object it is linked with, and one that is only looked for
mkdir -p test/stubs/reuse src/reuse
echo 'static const int VALUE = 1;' >test/stubs/reuse/Value.h
echo 'static const int LINKED = 1;' >src/reuse/Linked.h
echo '// looked for only' >src/reuse/Looked.h
printf '#include "../../reuse/Linked.h"\nint linkedValue() { return LINKED; }\n' >>src/hw/platform/MemoryUse.cpp
cat >test/test_link_reuse.cpp <<'C'
#include <cstdio>
#include "reuse/Value.h"
#if __has_include("src/reuse/Looked.h")
static const int LOOKED = 1;
#else
static const int LOOKED = 0;
#endif
#ifndef OPTION
#define OPTION 1
#endif
int linkedValue();
int main() { const bool ok = VALUE == 1 && LOOKED == 1 && OPTION == 1 && linkedValue() == 1; printf(ok ? "ALL OK\n" : "FAIL\n"); return ok ? 0 : 1; }
C
sed -i 's|^    test_link_\*) C="";;.*|    test_link_*) C="$d/src/hw/platform/MemoryUse.cpp";;|' test/run.sh
grep -q 'test_link_\*) C="$d/src' test/run.sh || { echo "FAIL: run.sh has no line for test_link_*, this test does not fit it any more"; exit 1; }

run;                                                    expect "${LINENO:-?}" 0 "ALL OK" "the first run"
run;                                                    expect "${LINENO:-?}" 0 "2 of 2 objects, 1 of 1 programs" "nothing changed: taken again"
reused() { run; expect "$1" 0 "2 of 2 objects, 1 of 1 programs" "after that change is undone, two runs later all is taken again"; }

echo 'static const int VALUE = 2;' >test/stubs/reuse/Value.h
run;                                                    expect "${LINENO:-?}" 1 "test_link_reuse: FAIL" "a header of the test changed"
run;                                                    expect "${LINENO:-?}" 1 "test_link_reuse: FAIL" "the program that fails is taken again, and fails"
echo 'static const int VALUE = 1;' >test/stubs/reuse/Value.h
run; reused "${LINENO:-?}"

echo 'static const int LINKED = 2;' >src/reuse/Linked.h
run;                                                    expect "${LINENO:-?}" 1 "test_link_reuse: FAIL" "a header of an object changed"
rm src/reuse/Linked.h
run;                                                    expect "${LINENO:-?}" 1 "BUILD FAILED" "a header is gone"
echo 'static const int LINKED = 1;' >src/reuse/Linked.h
run; reused "${LINENO:-?}"

mkdir -p test/reuse && echo 'static const int VALUE = 3;' >test/reuse/Value.h
run;                                                    expect "${LINENO:-?}" 1 "test_link_reuse: FAIL" "a new header is found before the other one"
rm -r test/reuse
run; reused "${LINENO:-?}"

mv src/reuse/Looked.h "$WORK/"
run;                                                    expect "${LINENO:-?}" 1 "test_link_reuse: FAIL" "a header that is only looked for is gone"
mv "$WORK/Looked.h" src/reuse/
run; reused "${LINENO:-?}"

cp test/run.sh "$WORK/run.sh"
sed -i 's|EXTRA -DPRESSURE_SENSOR"|EXTRA -DPRESSURE_SENSOR -DOPTION=2"|' test/run.sh
run;                                                    expect "${LINENO:-?}" 1 "test_link_reuse: FAIL" "an option changed"
cp "$WORK/run.sh" test/run.sh
run; reused "${LINENO:-?}"

# a program or an object that is not the one that was built
for made in "$WORK"/tmp/coffee_screen_test_*/made/*; do
  case "$made" in *MemoryUse*) echo broken >"$made";; esac
done
run;                                                    expect "${LINENO:-?}" 0 "1 of 2 objects, 0 of 1 programs" "an object was written over"
run; reused "${LINENO:-?}"

# a run at the same time in the same folder: refused, and the first one ends well
sh test/run.sh test_link_reuse >"$WORK/first" 2>&1 &
first=$!
tries=0
until [ -f "$(echo "$WORK"/tmp/coffee_screen_test_*.run)" ] || [ $tries -ge 100 ]; do sleep 0.05; tries=$((tries + 1)); done
run;                                                    expect "${LINENO:-?}" 1 "another run" "two runs at once"
wait $first || { cp "$WORK/first" "$WORK/out"; bad "${LINENO:-?}" "the run that was there first"; }
run; reused "${LINENO:-?}"

# a run that is killed leaves nothing to the next one, not even its lock
sh test/run.sh test_link_reuse >/dev/null 2>&1 &
killed=$!
sleep 0.7; kill -9 $killed 2>/dev/null || true; wait $killed 2>/dev/null || true; sleep 2   # (what it had started ends)
echo 'static const int VALUE = 2;' >test/stubs/reuse/Value.h
run;                                                    expect "${LINENO:-?}" 1 "test_link_reuse: FAIL" "after a run that was killed"

[ $status = 0 ] && echo "reuse_test: ALL OK"
exit $status
