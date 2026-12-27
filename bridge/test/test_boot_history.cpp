// The causes of the last starts (src/bridge/BootHistory.h)
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "BootHistory.h"

static BootHistory::Entry entry(uint32_t previousSeconds) {
  BootHistory::Entry e = {};
  e.previousSeconds = previousSeconds;
  return e;
}

int main() {
  {   // the numbers keep counting once the oldest are dropped, also after a save and a load
    BootHistory history;
    for (int i = 0; i < 25; i++) {
      history.add(entry(i), "v1");
    }
    assert(history.size() == BootHistory::KEPT);
    assert(history.get(0).number == 6 && history.get(19).number == 25);
    BootHistory loaded;
    assert(loaded.load(&history, sizeof(history)));
    loaded.add(entry(0), "v2");
    assert(loaded.get(19).number == 26 && strcmp(loaded.get(19).version, "v2") == 0);
  }
  {   // missing, cut or corrupt: an empty history, never a crash
    BootHistory history, loaded;
    history.add(entry(1), "a version far too long to fit in the space kept for it, cut at its end");
    assert(strlen(history.get(0).version) == BootHistory::VERSION_SIZE - 1);
    loaded.add(entry(1), "v1");
    assert(!loaded.load(nullptr, 0) && loaded.size() == 0);
    assert(!loaded.load(&history, sizeof(history) - 1) && loaded.size() == 0);
    unsigned char junk[sizeof(BootHistory)];
    memset(junk, 0xA5, sizeof(junk));
    assert(!loaded.load(junk, sizeof(junk)) && loaded.size() == 0);
    loaded.add(entry(1), "v1");
    assert(loaded.get(0).number == 1);
  }
  {   // what a run leaves to the next one
    RunTrace trace;
    memset(&trace, 0x5A, sizeof(trace));   // random after a power cut
    uint32_t lasted;
    bool frozen;
    trace.take(true, lasted, frozen);
    assert(lasted == RunTrace::UNKNOWN && !frozen);
    trace.running(90);
    trace.frozen = RunTrace::FROZEN;
    trace.take(true, lasted, frozen);
    assert(lasted == 90 && frozen);
    trace.take(true, lasted, frozen);   // a crash before the first running()
    assert(lasted == RunTrace::UNKNOWN && !frozen);
    trace.running(90);
    trace.take(false, lasted, frozen);   // after a power on, even a value that looks right
    assert(lasted == RunTrace::UNKNOWN && !frozen);
  }
  {   // the lines
    char line[BootHistory::LINE_SIZE];
    BootHistory history;
    history.add(entry(RunTrace::UNKNOWN), "abc1234 2026-12-27 14:00");
    BootHistory::format(line, sizeof(line), history.get(0), "power on", "");
    assert(strcmp(line, "start 1  power on | previous run unknown | version abc1234 2026-12-27 14:00") == 0);
    BootHistory::Entry e = entry(3 * 86400 + 4 * 3600 + 59);
    e.frozen = 1;
    history.add(e, "v");
    BootHistory::format(line, sizeof(line), history.get(1), "software restart (update or OTA)", "2027-01-02 03:04 UTC");
    assert(strcmp(line, "start 2  restart by the bridge: loop frozen | previous run 3d 4h | 2027-01-02 03:04 UTC | version v") == 0);
    BootHistory::format(line, sizeof(line), entry(3725), "r", "");
    assert(strstr(line, "previous run 1h 2m |"));
    BootHistory::format(line, sizeof(line), entry(75), "r", "");
    assert(strstr(line, "previous run 1m 15s |"));
  }
  printf("boot history: all tests passed\n");
  return 0;
}
