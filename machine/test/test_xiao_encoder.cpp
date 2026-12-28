// The ESP32-S3 (hw/platform/xiao_s3/EdgeQueue.h): the edges of the encoder between the interrupt and the loop
#include "src/hw/platform/xiao_s3/EdgeQueue.h"
#include "TestSupport.h"

static void inOrderWithTheirTimes() {
  EdgeQueue queue;
  uint8_t lines;
  int64_t us;
  int64_t now = 5000;
  uint32_t given = 0, noted = 0;
  for (int round = 0; round < 1000; round++) {      // the queue turns many times
    for (int i = 0; i < round % 200; i++) {
      now += 137;
      queue.note((uint8_t)(noted++ % 4), now);
    }
    const int64_t last = now;
    now += 100000;
    int64_t expected = last - 137LL * (round % 200 - 1);
    while (queue.take(now, lines, us)) {
      CHECK(lines == given++ % 4 && us == expected);
      expected += 137;
    }
    CHECK(given == noted && !queue.takeLost());
  }
}

// The low 32 bits of the clock (71 minutes) go back to 0 between the edge and the loop, and long after them
static void clockTurns() {
  for (int64_t turn = 1; turn < 5000; turn += 977) {
    EdgeQueue queue;
    uint8_t lines;
    int64_t us;
    const int64_t at = (turn << 32) - 300;
    queue.note(2, at);
    queue.note(3, at + 600);
    CHECK(queue.take(at + 1000000, lines, us) && lines == 2 && us == at);
    CHECK(queue.take(at + 1000000, lines, us) && lines == 3 && us == at + 600);
  }
}

// Too many: those that fitted are given, the loss is told once and only after them, nothing is noted before it is told
static void full() {
  EdgeQueue queue;
  uint8_t lines;
  int64_t us;
  for (int i = 0; i < EdgeQueue::EDGES + 10; i++) {
    queue.note((uint8_t)(i % 4), i);
  }
  CHECK(queue.take(10000, lines, us) && us == 0);
  queue.note(1, 9000);                              // there is room again, but edges are missing before this one
  int taken = 1;
  while (queue.take(10000, lines, us)) {
    CHECK(us == taken);
    taken++;
  }
  CHECK(taken == EdgeQueue::EDGES);
  CHECK(queue.takeLost() && !queue.takeLost());
  queue.note(1, 9500);
  CHECK(queue.take(10000, lines, us) && lines == 1 && us == 9500);

  queue.note(1, 9600);
  queue.clear();
  CHECK(!queue.take(10000, lines, us) && !queue.takeLost());
}

int main() {
  inOrderWithTheirTimes();
  clockTurns();
  full();
  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails != 0;
}
