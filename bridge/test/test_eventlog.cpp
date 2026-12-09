// Host test of EventLog: ./test/run.sh
#include <stdio.h>
#include <string.h>
#include "../lib/EventLog/src/EventLog.h"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { printf("FAILED line %d: %s\n", __LINE__, #c); failures++; } } while (0)

alignas(4) static unsigned char storage[16 + 5 * sizeof(EventLog::Entry) + 8];

int main() {
  memset(storage, 0xA5, sizeof(storage));   // random content: not ours
  EventLog log;
  CHECK(!log.begin(storage, sizeof(storage)));
  CHECK(log.boot() == 1);
  CHECK(log.size() == 0);

  log.add(10, "first");
  log.addf(20, "second %d", 2);
  EventLog::Entry e;
  CHECK(log.size() == 2 && log.total() == 2);
  CHECK(log.get(0, e) && e.ms == 10 && e.boot == 1 && strcmp(e.text, "first") == 0);
  CHECK(log.get(1, e) && strcmp(e.text, "second 2") == 0);
  CHECK(!log.get(2, e));

  // the ring: only the last ones stay, oldest first
  for (int i = 0; i < 10; i++) {
    log.addf(100 + i, "n%d", i);
  }
  CHECK(log.size() == 5);
  CHECK(log.total() == 12);
  CHECK(log.get(0, e) && strcmp(e.text, "n5") == 0);
  CHECK(log.get(4, e) && strcmp(e.text, "n9") == 0 && e.ms == 109);

  // a text too long is cut, control characters become spaces
  char longText[200];
  memset(longText, 'x', sizeof(longText));
  longText[199] = '\0';
  log.add(1, longText);
  CHECK(log.get(4, e) && strlen(e.text) == EventLog::TEXT_SIZE - 1);
  log.add(2, "a\nb\tc");
  CHECK(log.get(4, e) && strcmp(e.text, "a b c") == 0);

  // a restart that keeps the memory: the events stay, the boot number grows
  EventLog again;
  CHECK(again.begin(storage, sizeof(storage)));
  CHECK(again.boot() == 2);
  CHECK(again.size() == 5);
  again.add(5, "after restart");
  CHECK(again.get(4, e) && e.boot == 2 && strcmp(e.text, "after restart") == 0);

  // another size of storage: not ours
  EventLog other;
  CHECK(!other.begin(storage, sizeof(storage) - sizeof(EventLog::Entry)));
  CHECK(other.size() == 0);

  // unusable storage: nothing happens
  EventLog none;
  CHECK(!none.begin(nullptr, 0));
  none.add(1, "x");
  CHECK(none.size() == 0 && !none.get(0, e));

  if (failures == 0) printf("test_eventlog: ALL OK\n");
  return failures ? 1 : 0;
}
