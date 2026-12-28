// The scale held by the ESP32 (src/link/ScaleFeed.h): the battery before the weights, and a tare that is sent at once or never.
#include "TestSupport.h"
#include "src/link/FlashGate.h"
#include "src/link/ScaleFeed.h"

static void batteryFirst() {
  for (uint32_t start : {1000u, 0xFFFFFF00u}) {   // (millis() wraps in the middle of the second)
    ScaleFeed feed;
    uint32_t now = start;
    CHECK(!feed.batteryDue(false, -1, now) && !feed.weightsFlow());
    CHECK(!feed.batteryDue(true, -1, now) && !feed.weightsFlow());
    now += 400;
    CHECK(feed.batteryDue(true, 80, now) && feed.weightsFlow());
    for (int i = 0; i < 500; i++) { now += 10; CHECK(!feed.batteryDue(true, 79, now) && feed.weightsFlow()); }   // once
    // the link lost: a new connection starts it all again, the battery of the old one known or not
    CHECK(!feed.batteryDue(false, 79, now) && !feed.weightsFlow());
    CHECK(feed.batteryDue(true, 0, now) && feed.weightsFlow());   // (0 % is a battery)
  }
  printf("battery first: ok\n");
}

static void aBatteryThatNeverComes() {
  for (uint32_t start : {1000u, 0xFFFFFF00u}) {
    ScaleFeed feed;
    CHECK(!feed.batteryDue(true, -1, start));
    CHECK(!feed.batteryDue(true, -1, start + ScaleFeed::BATTERY_WAIT_MS - 1) && !feed.weightsFlow());
    CHECK(!feed.batteryDue(true, -1, start + ScaleFeed::BATTERY_WAIT_MS) && feed.weightsFlow());
    CHECK(!feed.batteryDue(true, 50, start + 5000) && feed.weightsFlow());   // too late: the weight is on the screen
    // a short connection does not count for the next one
    ScaleFeed cut;
    cut.batteryDue(true, -1, start);
    cut.batteryDue(false, -1, start + 1400);
    CHECK(!cut.batteryDue(true, -1, start + 1600) && !cut.weightsFlow());
    CHECK(!cut.batteryDue(true, -1, start + 1700) && !cut.weightsFlow());
  }
  printf("no battery: ok\n");
}

static void tare() {
  for (uint32_t at : {5000u, 0xFFFFFFF0u}) {
    TareRequest request;
    CHECK(!request.take(true, at));
    request.ask(at);
    CHECK(request.take(true, at + 10) && !request.take(true, at + 20));   // once
    request.ask(at);
    CHECK(!request.take(false, at + 10) && !request.take(true, at + 20));   // the scale away: forgotten, not kept for its return
    request.ask(at);
    CHECK(request.take(true, at + TareRequest::LATE_MS));
    request.ask(at);
    CHECK(!request.take(true, at + TareRequest::LATE_MS + 1) && !request.take(true, at + 20));   // the task was held by a connection
    request.ask(at);
    CHECK(request.take(true, at - 1));   // the clock read just before the request came
  }
  printf("tare: ok\n");
}

// What may pair a scale waits for the gate; what cannot goes on
static void whenItMayRun() {
  for (int bits = 0; bits < 32; bits++) {
    const bool connected = bits & 1, gate = bits & 2, finding = bits & 4, anyBond = bits & 8, bonded = bits & 16;
    const bool may = mayRunScale(connected, gate, finding, anyBond, bonded);
    if (connected || gate) CHECK(may);
    else if (finding) CHECK(may == anyBond);
    else CHECK(may == bonded);   // a second scale, unknown, with one already paired: at rest
  }
}

int main() {
  whenItMayRun();
  batteryFirst();
  aBatteryThatNeverComes();
  tare();
  FlashGate gate;
  CHECK(!gate.open());   // nothing is written before the first pass
  printf(fails ? "%d FAILED\n" : "ALL OK\n", fails);
  return fails != 0;
}
