// PumpDimmer (test): the frames sent to the DimmerLink on Serial1 (kept in Serial1.out by the stub) and what the driver does with the
// answers the test puts in Serial1.in: level confirmed, lost answers tried again later, frequency and readiness, reset of a module that
// answers 0 Hz, level sent again to a module that lost it.
#include <cstdio>
#include <string>
#include <initializer_list>
#include "src/Config.h"
#include "src/drivers/PumpDimmer.h"
#include "TestSupport.h"

static std::string frame(std::initializer_list<int> bytes) {
  std::string s;
  for (int b : bytes) s += (char)b;
  return s;
}

static const std::string FREQUENCY = frame({0x02, 0x52});
static const std::string GET_LEVEL = frame({0x02, 0x47, 0x00});
static const std::string RESET = frame({0x02, 0x58});
static std::string setLevel(int level) { return frame({0x02, 0x53, 0x00, level}); }

// The passes of the loop (one every 2 ms) until the driver sends a frame, for maxMs at most. Returns the frame ("" if none), or the one
// already sent during the passes of answer(); the time is then the time it was sent, the test answers at once.
static std::string next(PumpDimmer &d, uint32_t maxMs) {
  if (!Serial1.out.empty()) {
    const std::string s = Serial1.out;
    Serial1.out.clear();
    return s;
  }
  for (uint32_t end = t + maxMs; t < end; t += 2) {
    d.update(t);
    if (!Serial1.out.empty()) {
      const std::string s = Serial1.out;
      Serial1.out.clear();
      t += 2;
      return s;
    }
  }
  return "";
}

// The answer of the module, read on the next passes
static void answer(PumpDimmer &d, std::initializer_list<int> bytes) {
  Serial1.in = frame(bytes);
  for (int i = 0; i < 3; i++, t += 2) {
    d.update(t);
  }
}

// The next check, answered: the frequency given, or the level the module has
static void answerCheck(PumpDimmer &d, int hz, int moduleLevel) {
  const std::string s = next(d, DIMMER_CHECK_MS + 10);
  if (s == FREQUENCY) {
    answer(d, {0x00, hz});
  } else if (s == GET_LEVEL) {
    answer(d, {0x00, moduleLevel});
  } else {
    CHECK(false);
  }
}

int main() {
  t = 1000;
  PumpDimmer d;
  d.begin();

  // 1. at start the level 0 is sent first; the answer 00 confirms it
  CHECK(next(d, 10) == setLevel(0));
  CHECK(d.level() == -1);
  answer(d, {0x00});
  CHECK(d.level() == 0);

  // 2. then the frequency: 50 Hz, ready
  CHECK(!d.ready(t));
  CHECK(next(d, 10) == FREQUENCY);
  answer(d, {0x00, 50});
  CHECK(d.frequency() == 50 && d.ready(t));

  // 3. a new level: sent at once, before any check; its answer is lost (nothing comes): nothing more is sent for about
  //    DIMMER_ANSWER_MS + DIMMER_RETRY_MS, then the same frame again
  d.setLevel(100);
  CHECK(next(d, 10) == setLevel(100));
  const uint32_t sentAt = t;
  CHECK(next(d, 1000) == setLevel(100));
  printf("level sent again after %lu ms\n", (unsigned long)(t - sentAt));
  CHECK(t - sentAt >= DIMMER_ANSWER_MS + DIMMER_RETRY_MS - 4 && t - sentAt <= DIMMER_ANSWER_MS + DIMMER_RETRY_MS + 10);
  answer(d, {0x00});
  CHECK(d.level() == 100);

  // 4. the checks come in turn, the level then the frequency: the module has 100 %, nothing to do
  CHECK(next(d, DIMMER_CHECK_MS + 10) == GET_LEVEL);
  answer(d, {0x00, 100});
  CHECK(next(d, DIMMER_CHECK_MS + 10) == FREQUENCY);
  answer(d, {0x00, 50});
  CHECK(d.ready(t) && d.level() == 100);

  // 5. a short answer (the second byte lost while the USB was written) is not taken
  CHECK(next(d, DIMMER_CHECK_MS + 10) == GET_LEVEL);
  answer(d, {0x00});
  CHECK(next(d, 10).empty());   // (the end of its time)
  CHECK(d.level() == 100);

  // 6. the module restarted (it gives 0 %): the level is sent again
  answerCheck(d, 50, 100);
  CHECK(next(d, DIMMER_CHECK_MS + 10) == GET_LEVEL);
  answer(d, {0x00, 0});
  CHECK(d.level() == -1);
  CHECK(next(d, 10) == setLevel(100));
  answer(d, {0x00});
  CHECK(d.level() == 100);

  // 7. the module answers 0 Hz (it started before the mains): it is reset (02 58), nothing is sent for DIMMER_RESET_WAIT_MS, then the
  //    level again
  std::string s = next(d, DIMMER_CHECK_MS + 10);
  if (s == GET_LEVEL) {
    answer(d, {0x00, 100});
    s = next(d, DIMMER_CHECK_MS + 10);
  }
  CHECK(s == FREQUENCY);
  answer(d, {0x00, 0});
  CHECK(d.frequency() == 0);
  CHECK(next(d, 10) == RESET);
  const uint32_t resetAt = t;
  CHECK(d.level() == -1);
  CHECK(next(d, DIMMER_RESET_WAIT_MS + 100) == setLevel(100));
  CHECK(t - resetAt >= DIMMER_RESET_WAIT_MS - 10);
  answer(d, {0x00});
  CHECK(d.level() == 100);

  //    a second 0 Hz soon after does not reset it again before DIMMER_RESET_EVERY_MS
  for (int i = 0; i < 4; i++) {
    answerCheck(d, 0, 100);
    CHECK(Serial1.out.find(RESET) == std::string::npos);
  }

  // 8. no good frequency for DIMMER_OFFLINE_MS: not ready; a silent module is not reset (silent is not 0 Hz), it is still asked
  CHECK(!d.ready(t));
  int asked = 0;
  for (int i = 0; i < 6; i++) {
    s = next(d, DIMMER_CHECK_MS + 10);
    CHECK(s != RESET);
    asked += !s.empty();
  }
  CHECK(asked >= 5);

  // 9. good again: ready
  answerCheck(d, 50, 100);
  answerCheck(d, 50, 100);
  CHECK(d.frequency() == 50 && d.ready(t));

  if (fails == 0) printf("test_pump_dimmer: ALL OK\n");
  return fails ? 1 : 0;
}
