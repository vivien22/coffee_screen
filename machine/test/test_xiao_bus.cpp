// The task of the I2C bus of the XIAO: who has the bus when (BusSchedule), and the request of the loop and its answer (BusRequest)
#include "src/hw/platform/xiao_s3/BusRequest.h"
#include "src/hw/platform/xiao_s3/BusSchedule.h"
#include "src/hw/platform/xiao_s3/BusWatch.h"
#include "src/hw/platform/xiao_s3/SlotClock.h"
#include "TestSupport.h"

static const uint32_t SLOT = BusSchedule::SLOT_US;

static void slots() {
  BusSchedule s;
  CHECK(!s.wake(0).isNew && !s.wake(SLOT - 1).isNew);
  BusSchedule::Slot slot = s.wake(SLOT);
  CHECK(slot.isNew && slot.missed == 0 && slot.onTime);
  CHECK(!s.wake(SLOT + 2000).isNew);                                  // woken again by a request
  slot = s.wake(2 * SLOT + 1000); CHECK(slot.isNew && slot.missed == 0 && slot.onTime);
  slot = s.wake(3 * SLOT + 1001); CHECK(slot.isNew && slot.missed == 0 && !slot.onTime);
  slot = s.wake(14 * SLOT);       CHECK(slot.isNew && slot.missed == 10 && slot.onTime);
  const uint64_t hours = 30ull * 3600 * 1000000 / SLOT * SLOT;        // past the 71 minutes of 32 bits of us
  BusSchedule t; t.wake(hours);
  slot = t.wake(hours + SLOT);    CHECK(slot.isNew && slot.missed == 0 && slot.onTime);
}

static void services() {
  BusSchedule s;
  uint64_t at = SLOT;
  auto next = [&]() { at += SLOT; s.wake(at); };
  next(); CHECK(s.choose(true, at + 1000, true, true, 0) == BusSchedule::SERVE_REQUEST);          // the loop first
  CHECK(s.choose(false, at + 1300, true, true, 0) == BusSchedule::SERVE_NOTHING);                 // one thing per slot
  next(); CHECK(s.choose(true, at + 1000, false, true, 0) == BusSchedule::SERVE_EXPANDER);
  CHECK(s.choose(false, at + 1300, true, false, 0) == BusSchedule::SERVE_NOTHING);
  next(); CHECK(s.choose(true, at + 1000, true, true, 10) == BusSchedule::SERVE_EXPANDER);        // it has waited enough
  next(); CHECK(s.choose(true, at + 1000, false, false, 0) == BusSchedule::SERVE_NOTHING);
  CHECK(s.choose(false, at + 1100, false, true, 0) == BusSchedule::SERVE_NOTHING);                // the expander waits for a slot
  CHECK(s.choose(false, at + 1200, true, true, 0) == BusSchedule::SERVE_REQUEST);                 // the loop does not
  next(); s.choose(true, at + 1000, false, false, 0);
  CHECK(s.choose(false, at + SLOT - 599, true, false, 0) == BusSchedule::SERVE_NOTHING);          // no time left before the next conversion
  next(); CHECK(s.choose(true, at + 1000, true, false, 0) == BusSchedule::SERVE_REQUEST);

  // both always wait: neither starves
  int requests = 0, expander = 0; uint32_t late = 0;
  for (int i = 0; i < 400; i++) {
    next(); late += 3;
    const BusSchedule::Service what = s.choose(true, at + 1000, true, true, late);
    requests += what == BusSchedule::SERVE_REQUEST;
    if (what == BusSchedule::SERVE_EXPANDER) { expander++; late = 0; }
  }
  CHECK(requests + expander == 400 && expander >= 75 && requests >= 250);
}

// A look of the loop in every ms, from..to; the time of the first one that says stuck, 0 for none
static uint32_t firstStuck(BusWatch &w, uint32_t from, uint32_t to) {
  for (uint32_t now = from; now <= to; now++) {
    if (w.stuck(now)) {
      return now;
    }
  }
  return 0;
}

static void stuckTransaction() {
  // Between two transactions, and through the longest healthy ones, one after the other: nothing
  BusWatch w;
  CHECK(firstStuck(w, 1, 5000) == 0);
  for (uint32_t now = 5001; now < 9000; now += 5) {
    w.begins();
    CHECK(firstStuck(w, now, now + 4) == 0);
    w.ends();
  }

  // One that does not end: before the pressure is a fault (100 ms), once, then again if nothing has changed
  w.begins();
  CHECK(firstStuck(w, 9000, 9100) == 9022);
  CHECK(firstStuck(w, 9023, 9100) == 9044);
  w.ends();
  CHECK(firstStuck(w, 9045, 9200) == 0);

  // A write of the flash in the middle of one stops the loop too: the transaction ends just after, it is not cut
  w.begins();
  CHECK(!w.stuck(10000) && !w.stuck(10050) && !w.stuck(10051));
  w.ends();
  CHECK(!w.stuck(10052));
  // ...and a loop that never looks between two transactions does not take them for one
  w.begins();
  CHECK(!w.stuck(10060));
  w.ends();
  w.begins();
  CHECK(!w.stuck(10090) && firstStuck(w, 10091, 10200) == 10112);

  // Across the wrap of millis(), and after a long silence of the loop
  BusWatch v;
  v.begins();
  CHECK(!v.stuck(0xFFFFFFF5UL) && !v.stuck(9) && v.stuck(11));
}

static void requests() {
  BusRequest r;
  BusRequest::Job job;
  bool ok = false;
  uint8_t out[8] = {9, 9, 9, 9, 9, 9, 9, 9};
  const uint8_t level[] = {0x10, 60};

  CHECK(!r.take(job) && !r.collect(1, ok, out));
  CHECK(r.post(0x50, false, level, 0) == 0 && r.post(0x50, false, level, 9) == 0 && !r.waiting());

  uint32_t n = r.post(0x50, false, level, 2);
  CHECK(n != 0 && r.waiting() && !r.collect(n, ok, out));
  CHECK(r.take(job) && !r.waiting() && !r.take(job));
  CHECK(job.address == 0x50 && !job.isRead && job.length == 2 && job.data[0] == 0x10 && job.data[1] == 60);
  CHECK(!r.collect(n, ok, out) && r.finish(job, true) && !r.finish(job, true));
  CHECK(r.collect(n, ok, out) && ok && out[0] == 9);                  // a write gives no data
  CHECK(!r.collect(n, ok, out));                                      // once

  n = r.post(0x50, true, nullptr, 1);
  r.take(job); CHECK(job.isRead); job.data[0] = 42; r.finish(job, false);
  CHECK(r.collect(n, ok, out) && !ok && out[0] == 9);                 // a read that failed writes nothing
  n = r.post(0x50, true, nullptr, 1);
  r.take(job); job.data[0] = 42; job.data[1] = 43; r.finish(job, true);
  CHECK(r.collect(n, ok, out) && ok && out[0] == 42 && out[1] == 9);

  // given up before it is begun: never made
  r.post(0x50, false, level, 2); r.giveUp();
  CHECK(!r.waiting() && !r.take(job));

  // given up while it is made: its late answer is refused, also when the next request waits, is made, or is answered
  for (int next = 0; next < 3; next++) {
    BusRequest q; BusRequest::Job old, fresh;
    const uint32_t first = q.post(0x50, true, nullptr, 1);
    q.take(old); old.data[0] = 1; q.giveUp();
    const uint32_t second = q.post(0x50, true, nullptr, 1);
    CHECK(second != first);
    if (next >= 1) { q.take(fresh); fresh.data[0] = 2; }
    if (next == 2) CHECK(q.finish(fresh, true));
    CHECK(!q.finish(old, true));
    CHECK(q.collect(second, ok, out) == (next == 2));
    if (next == 0) { CHECK(q.take(fresh)); fresh.data[0] = 2; }
    if (next < 2) { CHECK(q.finish(fresh, true) && q.collect(second, ok, out)); }
    CHECK(ok && out[0] == 2);
  }
  // answered just when it is given up: the next one does not take it
  n = r.post(0x50, true, nullptr, 1); r.take(job); r.finish(job, true); r.giveUp();
  CHECK(!r.collect(n, ok, out));
  n = r.post(0x50, true, nullptr, 1);
  CHECK(!r.collect(n, ok, out) && r.take(job));
}

// The clock of the slots follows the ticks, whatever the difference between the timer and the clock of the chip, or a tick served late
static void clockOfTheSlots() {
  for (int period : {2499, 2500, 2501, 2525}) {
    SlotClock clock;
    BusSchedule schedule;
    int64_t us = 1000;
    int fresh = 0, late = 0;
    const int N = 400000;   // 1000 s
    for (int i = 0; i < N; i++) {
      us += period;
      const int served = i % 97 == 0 ? 60 : 3;
      clock.tick(us + served);
      const BusSchedule::Slot slot = schedule.wake(clock.elapsedUs([&] { return us + served + 5; }));
      fresh += slot.isNew && slot.missed == 0;
      late += !slot.onTime;
      CHECK(!schedule.wake(clock.elapsedUs([&] { return us + 2400; })).isNew);
    }
    CHECK(fresh == N && late == 0);
  }
  // the flash is written: the ticks are counted, the task finds the slot it is in; then a tick that never comes begins no slot
  SlotClock clock;
  BusSchedule schedule;
  int64_t us = 0;
  for (int i = 0; i < 20; i++) clock.tick(us += 2500);
  BusSchedule::Slot slot = schedule.wake(clock.elapsedUs([&] { return us + 700; }));
  CHECK(slot.isNew && slot.missed == 19 && slot.onTime);
  CHECK(!schedule.wake(clock.elapsedUs([&] { return us + 90000; })).isNew);
  clock.tick(us += 100000);
  slot = schedule.wake(clock.elapsedUs([&] { return us; }));
  CHECK(slot.isNew && slot.missed == 0 && slot.onTime);
  // a tick between the two readings of the task: the time is the one of the new slot
  int reads = 0;
  CHECK(clock.elapsedUs([&] { if (reads++ == 0) { clock.tick(us + 2500); return us + 2400; } return us + 2510; }) == 22 * 2500 + 10 && reads == 2);
}

int main() {
  slots();
  stuckTransaction();
  clockOfTheSlots();
  services();
  requests();
  printf(fails ? "%d FAILED\n" : "all passed\n", fails);
  return fails != 0;
}
