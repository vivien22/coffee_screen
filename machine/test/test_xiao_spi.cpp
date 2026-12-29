// The SPI bus of the ESP32-S3, shared by the screen and the probe of the boiler (src/hw/platform/SpiBus.h): the real drawing code and the real
// TemperatureSensor, each a task here, over a false mutex and a clock in microseconds. The control cuts into the display at any call that reaches the
// bus and goes to the end of its pass, as a task of a higher priority of the same core does.
#include <math.h>
#include <string.h>
#include <string>
#include "src/common/config/Config.h"
#include "src/hw/drivers/TemperatureSensor.h"
#include "src/hw/platform/SpiBus.h"
#include "src/hw/platform/xiao_s3/SpiBusTurns.h"
#include "src/user/display/Display.h"
#include "FakeMax31865.h"
#include "TestSupport.h"

uint16_t frameBuffer[240 * 240];
static const uint32_t BAND = 2400;   // as at 20 MHz
uint32_t stubBandPixels = BAND;

// ---------- The two tasks and their clock ----------
enum Task : uint8_t { NOBODY, DISPLAY_TASK, CONTROL_TASK };
static Task running = DISPLAY_TASK, holder = NOBODY;

static double now = 0;                       // us
static double drawn = 0;                     // us of the display alone
static void (*controlPass)() = nullptr;      // nullptr: one loop, nothing cuts in
static double nextPass = 0;
static const double PERIOD_US = 5000;

// Time goes by in the display, and the control has its passes in it
static void spend(double us) {
  double until = now + us;
  while (controlPass && running == DISPLAY_TASK && nextPass <= until) {
    const double left = until - nextPass;
    now = nextPass;
    running = CONTROL_TASK;
    controlPass();
    running = DISPLAY_TASK;
    while (nextPass <= now) nextPass += PERIOD_US;   // vTaskDelayUntil(): its passes keep their grid
    until = now + left;
  }
  now = until;
  drawn += us;
  t = (unsigned long)(now / 1000);
}

struct FakeMutex {
  int sleeps = 0, takes = 0;
  double refusedAt = -1, longestWait = 0;   // us of drawing between a refusal and the moment the bus is given back
  double takenAt = 0, longestHold = 0;      // us of drawing between a take and its give

  void take() {
    spend(1);
    CHECK(holder == NOBODY);    // held by the same task: it would be blocked for good; the control never sleeps with it
    holder = running;
    takes++;
    takenAt = drawn;
    spend(1);
  }
  bool tryTake() {
    if (holder != NOBODY) {
      if (refusedAt < 0) refusedAt = drawn;
      return false;
    }
    holder = running;
    takes++;
    return true;
  }
  void give() {
    CHECK(holder == running);
    holder = NOBODY;
    if (running == DISPLAY_TASK && drawn - takenAt > longestHold) longestHold = drawn - takenAt;
    if (running == DISPLAY_TASK && refusedAt >= 0) {
      if (drawn - refusedAt > longestWait) longestWait = drawn - refusedAt;
      refusedAt = -1;
    }
    spend(1);
  }
  void sleepTick() {
    CHECK(running == DISPLAY_TASK && holder != DISPLAY_TASK);
    sleeps++;
    spend((floor(now / 1000) + 1) * 1000 - now);   // up to the next tick: less than 1 ms for the first one
  }
};
static FakeMutex mutex;
static SpiBusTurns<FakeMutex> turns(mutex);
static bool noTurns = false;   // a display that looks at no flag: what the turns are worth
void spiBusTake() { if (noTurns) mutex.take(); else turns.take(); }
bool spiBusTryTake(bool comesBack) { return turns.tryTake(comesBack); }
void spiBusGive() { turns.give(); }
bool spiBusWanted() { return !noTurns && turns.wanted(); }

// ---------- Every access of both devices ----------
static int withoutLock = 0;
static double microsecondsPerPixel = 0.8;    // 16 bits at 20 MHz
static double microsecondsPerCall = 0;       // a command, a window

static void screenCalled(uint32_t pixels) {
  if (holder != DISPLAY_TASK || running != DISPLAY_TASK) withoutLock++;
  spend(pixels ? pixels * microsecondsPerPixel : microsecondsPerCall);
}
static Task probeTask = CONTROL_TASK;        // (the setup reads it too)
static void probeCalled() {
  if (holder != running || running != probeTask) withoutLock++;
}

static uint16_t registerAt(double celsius) {
  const double A = 3.9083e-3, B = -5.775e-7;
  return (uint16_t)((uint16_t)(RNOMINAL * (1 + A * celsius + B * celsius * celsius) / RREF * 32768.0 + 0.5) << 1);
}
static void newBus() {
  controlPass = nullptr;
  running = DISPLAY_TASK;
  spiBusTryTake(false);   // (it lowers the flag)
  spiBusGive();
  mutex = FakeMutex();
  fakeProbe = FakeMax31865();
  rtdRegister = registerAt(93);
}
static void begin(TemperatureSensor &probe) {
  probeTask = running;
  probe.begin();
  probeTask = CONTROL_TASK;
}
// A pass of the control, called by hand, at a time
static void look(TemperatureSensor &probe, uint32_t ms) {
  const Task before = running;
  running = CONTROL_TASK;
  t = ms;
  now = ms * 1000.0;
  probe.update(ms);
  running = before;
}

// ---------- The turns ----------
static void theTurns() {
  newBus();
  turns.take();
  CHECK(holder == DISPLAY_TASK && mutex.sleeps == 0);

  // Refused: only a caller that comes back is waited for
  running = CONTROL_TASK;
  CHECK(!turns.tryTake(false) && !turns.wanted());
  CHECK(!turns.tryTake(true) && turns.wanted());
  running = DISPLAY_TASK;
  turns.give();

  // The control does not come: 6 sleeps, more than 5 ms and 6 at most wherever in a tick they begin, and the drawing goes on. Again before the next one
  for (double inTick : {0.0, 1.0, 500.0, 998.0}) {
    now = ceil(now / 1000) * 1000 + inTick;
    const double from = now;
    mutex.sleeps = 0;
    turns.take();
    CHECK(mutex.sleeps == SpiBusTurns<FakeMutex>::LEAVE_FREE_MS && now - from > 5000 && now - from <= 6002 && holder == DISPLAY_TASK);
    turns.give();
  }

  // It comes in the middle: the sleeps end with it, and the next drawing does not wait
  static int comes;
  comes = 0;
  controlPass = [] {
    comes++;
    CHECK(turns.tryTake(true));
    turns.give();
  };
  nextPass = now + 2500;
  mutex.sleeps = 0;
  turns.take();
  CHECK(comes == 1 && mutex.sleeps == 3 && !turns.wanted());
  controlPass = nullptr;
  turns.give();
  turns.take();
  CHECK(mutex.sleeps == 3);
  turns.give();
  printf("the turns: ok\n");
}

// ---------- The probe ----------
static void refusedReading() {
  for (uint32_t start : {1000u, 0xFFFFFFFFu - 400u}) {
    newBus();
    TemperatureSensor probe(PIN_MAX31865_CS);
    now = start * 1000.0;
    t = start;
    begin(probe);
    CHECK(probe.isValid() && holder == NOBODY);

    // Due, and the screen has the bus: nothing is sent, nothing is noted, and it is due again in the next pass
    rtdRegister = registerAt(80);
    fakeProbe.bytes = 0;
    spiBusTake();
    look(probe, start + 249);
    CHECK(!spiBusWanted());   // (not due)
    for (uint32_t ms = 250; ms < 280; ms += 5) {
      look(probe, start + ms);
      CHECK(spiBusWanted() && holder == DISPLAY_TASK && fakeProbe.bytes == 0);
      CHECK(probe.isValid() && probe.celsius() > 92.9 && probe.sinceReading(start + ms) == ms);
    }
    now = (start + 279) * 1000.0;
    controlPass = nullptr;
    spiBusGive();
    look(probe, start + 280);
    CHECK(!spiBusWanted() && holder == NOBODY && fakeProbe.bytes == 4 && probe.sinceReading(start + 280) == 0 && probe.celsius() < 92.9);

    // Then a whole period again
    look(probe, start + 529);
    CHECK(fakeProbe.bytes == 4);
    look(probe, start + 530);
    CHECK(fakeProbe.bytes == 8);

    // A display that hangs with the bus: the age of the reading is all that says it, no fault; it comes back by itself
    spiBusTake();
    for (uint32_t ms = 535; ms <= 1600; ms += 5) look(probe, start + ms);
    CHECK(probe.sinceReading(start + 1600) > PROBE_SILENT_MS && probe.isValid() && probe.configsLost() == 0);
    running = DISPLAY_TASK;
    spiBusGive();
    look(probe, start + 1605);
    CHECK(probe.sinceReading(start + 1605) == 0 && probe.isValid() && probe.takeLongestGap() == 1075);
  }
  printf("a reading refused: ok\n");
}

static void everyPathGivesTheBus() {
  // A good reading, the fault bit, out of range, a configuration lost, a chip that no longer takes its own
  struct { uint16_t rtd; uint8_t config; bool deaf; } cases[] = {
    {registerAt(93), 0xC1, false}, {(uint16_t)(registerAt(93) | 1), 0xC1, false}, {0, 0xC1, false}, {0xFFFE, 0xC1, false}, {registerAt(93), 0x81, false}, {registerAt(93), 0x81, true}};
  for (const auto &c : cases) {
    newBus();
    TemperatureSensor probe(PIN_MAX31865_CS);
    now = 1000000;
    t = 1000;
    begin(probe);
    fakeProbe.held = rtdRegister = c.rtd;
    fakeProbe.config = c.config;
    fakeProbe.deaf = c.deaf;
    const int takes = mutex.takes, bytes = fakeProbe.bytes;
    look(probe, 1250);
    CHECK(holder == NOBODY && mutex.takes == takes + 1 && fakeProbe.bytes > bytes);

    // The diagnosis: one take for all of it
    char text[200];
    running = CONTROL_TASK;
    probe.takeDiagnosis(text, sizeof(text));
    CHECK(holder == NOBODY && mutex.takes == takes + 2 && std::string(text).find("| config 0x") != std::string::npos);
    running = DISPLAY_TASK;
  }

  // The diagnosis while the screen has the bus: it says so, asks for no room, and what it counts is still there for the next one
  newBus();
  TemperatureSensor probe(PIN_MAX31865_CS);
  now = 1000000;
  t = 1000;
  begin(probe);
  look(probe, 1250);
  spiBusTake();
  running = CONTROL_TASK;
  fakeProbe.bytes = 0;
  char text[200];
  probe.takeDiagnosis(text, sizeof(text));
  CHECK(std::string(text) == "PROBE ok | not tested, the screen is being drawn: ask again" && fakeProbe.bytes == 0 && !spiBusWanted());
  running = DISPLAY_TASK;
  spiBusGive();
  running = CONTROL_TASK;
  probe.takeDiagnosis(text, sizeof(text));
  CHECK(std::string(text).find("PROBE ok | config 0xC1 test 0x00 | 2 readings, 0 faults") == 0);
  running = DISPLAY_TASK;
  printf("the bus given back on every path: ok\n");
}

// ---------- The screen ----------
static uint8_t curveTenths[120], curveSetpoints[120];
static PressureCurve curveOf(uint16_t count) {
  for (int i = 0; i < 120; i++) {
    curveTenths[i] = (uint8_t)(i < 30 ? i * 3 : 90 - i / 4);
    curveSetpoints[i] = (uint8_t)(i < 30 ? 30 : 90);
  }
  PressureCurve curve;
  curve.tenths = curveTenths;
  curve.setpoints = curveSetpoints;
  curve.count = count;
  curve.total = 120;
  return curve;
}
static void ring(ArcLook look, uint8_t fading, uint8_t dot) {
  ArcLook looks[ARC_SEGMENTS];
  for (ArcLook &one : looks) one = look;
  drawArc(looks, fading, dot);
}

// One of each kind of drawing; the long ones first (the whole screen, the picture, the ring, the graph, the large digits)
static void (*const DRAWINGS[])() = {
  [] { clearScreen(); },
  [] { showStandbyPicture(); },
  [] { clearScreen(); ring(ARC_FAINT, 0, ARC_NO_DOT); },
  [] { ring(ARC_FADING, 120, 40); },
  [] { drawPressureGraph(curveOf(120), true); },
  [] { drawPressureGraph(curveOf(80), false, 60); },
  [] { eraseArc(); },
  [] { drawSteamIcon(); drawSteamTemperature(143, false); drawSteamPressure(1.3f, true); },
  [] { drawSteamTemperature(0, true); drawHeaterIndicator(true, true); },
  [] { clearScreen(); drawIcons(); drawDrop(true, DROP_WATER, 12); drawTemperature(93.2, TEXT_SIZE_LARGE); },
  [] { drawVolume(36, TEXT_SIZE_LARGE, PHASE_TAG_NONE, true); drawDuration(27, TEXT_SIZE_LARGE, PHASE_TAG_NONE, true); drawTopName("Adaptive", true); },
  [] { clearScreen(); drawProfileTitle(); drawProfileName("Adaptive", true); drawProfileDots(2, 6); drawProfileNumber(120, 3, 2, 1, 100); },
};

static void everyDrawing() {
  newBus();
  beginDisplay();
  CHECK(holder == NOBODY && mutex.takes >= 2);
  for (void (*draw)() : DRAWINGS) {
    const int takes = mutex.takes;
    draw();
    CHECK(holder == NOBODY && mutex.takes > takes && mutex.sleeps == 0);
  }
  CHECK(unfinishedWindows() == 0);
  printf("every drawing under the lock: ok (%d takes)\n", mutex.takes);
}

// ---------- The bands ----------
static uint32_t pixelsHash = 0;
static void hashPixel(int16_t x, int16_t y, uint16_t color) {
  pixelsHash = (pixelsHash ^ (uint32_t)(x + 256 * y + color * 65536u)) * 16777619u;
}
struct Picture {
  uint32_t hash, frame;   // the pixels in the order they are sent, and what the screen shows
  long windows;
  int takes, sleeps;
};
static Picture pictureOf(void (*draw)(), uint32_t band, bool probeWaits) {
  memset(frameBuffer, 0x5A, sizeof(frameBuffer));
  newBus();
  for (uint8_t field = 0; field < 3; field++) forgetField(field);
  if (probeWaits) {   // refused for ever: the bus is given up at every place where it may be
    holder = DISPLAY_TASK;
    running = CONTROL_TASK;
    spiBusTryTake(true);
    running = DISPLAY_TASK;
    holder = NOBODY;
  }
  stubBandPixels = band;
  pixelsHash = 1;
  pixelSent() = hashPixel;
  const long windows = screenTraffic().windows;
  draw();
  pixelSent() = nullptr;
  stubBandPixels = BAND;
  CHECK(holder == NOBODY && unfinishedWindows() == 0);
  Picture picture = {pixelsHash, 1, screenTraffic().windows - windows, mutex.takes, mutex.sleeps};
  for (uint16_t color : frameBuffer) picture.frame = (picture.frame ^ color) * 16777619u;
  return picture;
}

static void bandsChangeNoPixel() {
  microsecondsPerCall = 16;
  int cuts = 0;
  for (void (*draw)() : DRAWINGS) {
    const Picture whole = pictureOf(draw, 1u << 24, false);
    for (uint32_t band : {240u, 1200u, BAND, 4800u}) {
      const Picture alone = pictureOf(draw, band, false), waited = pictureOf(draw, band, true);
      CHECK(alone.hash == whole.hash && alone.frame == whole.frame && waited.hash == whole.hash && waited.frame == whole.frame);
      CHECK(alone.takes == whole.takes && alone.sleeps == 0);            // nobody waits: the bus is kept
      CHECK(waited.takes >= whole.takes && waited.windows == alone.windows);
      cuts += waited.takes - whole.takes;
      CHECK(mutex.longestHold <= (band + 20) * microsecondsPerPixel + 2 * microsecondsPerCall + 5);   // (the last window, CS twice)
    }
  }
  CHECK(cuts > 100);
  printf("the bands change no pixel: ok (%d cuts)\n", cuts);
}

// ---------- The two tasks ----------
static TemperatureSensor *theProbe = nullptr;
static double slowUs = 0;       // the longest wait of a pass for the dimmer, before the probe
static int slowInARow = 0;      // the transactions of one operation of the dimmer, one pass in two (DIMMER_STEP_MS), every 50 ms
static int passes = 0, refusals = 0, longestRun = 0;
static uint32_t seed = 1;
static double random01() {
  seed = seed * 1103515245u + 12345u;
  return ((seed >> 8) & 0xFFFF) / 65535.0;
}
static void pass() {
  const int place = passes++ % 10;
  now += 50 + (place % 2 == 0 && place / 2 < slowInARow ? slowUs * random01() : 0);
  t = (unsigned long)(now / 1000);
  const double began = now;
  theProbe->update((uint32_t)t);
  refusals = spiBusWanted() ? refusals + 1 : 0;
  if (refusals > longestRun) longestRun = refusals;
  now = began + 60;
}

struct Worst {
  int refusals;
  uint32_t gapMs;
  double waitUs;
};
// The control starts at every place of a drawing in turn, while the screen never stops drawing
static Worst animations(double perPixel, double slow, int inARow) {
  microsecondsPerPixel = perPixel;
  slowUs = slow;
  slowInARow = inARow;
  Worst worst = {0, 0, 0};
  for (double phase = 0; phase < PERIOD_US; phase += 37) {
    newBus();
    now = 1000000;
    t = 1000;
    TemperatureSensor probe(PIN_MAX31865_CS);
    begin(probe);
    theProbe = &probe;
    passes = (int)(phase / 37);
    refusals = longestRun = 0;
    nextPass = now + phase;
    controlPass = pass;
    for (int i = 0; now < 2200000; i++) DRAWINGS[(i + (int)phase) % (sizeof(DRAWINGS) / sizeof(DRAWINGS[0]))]();
    controlPass = nullptr;
    CHECK(probe.isValid());
    const uint32_t gap = probe.takeLongestGap();
    if (longestRun > worst.refusals) worst.refusals = longestRun;
    if (gap > worst.gapMs) worst.gapMs = gap;
    if (mutex.longestWait > worst.waitUs) worst.waitUs = mutex.longestWait;
  }
  microsecondsPerPixel = 0.8;
  return worst;
}

// From one reading to the next, in ms: the period, up to the next pass, a pass per refusal, the wait of the last pass, and the rounding of millis()
static uint32_t boundMs(int refused, double slow) { return SENSOR_PERIOD_MS + 5 + 5 * refused + (uint32_t)(slow / 1000) + 1; }

static void probeNeverStarves() {
  for (double perPixel : {0.4, 0.8, 1.4}) {   // 40 MHz, 20 MHz, and 20 MHz with 75 % more to prepare the pixels
    // Passes that wait for nothing: ONE refusal at most
    Worst worst = animations(perPixel, 0, 0);
    printf("  %.1f us a pixel: %d refusal, %u ms between two readings, the bus given back after %.1f ms\n", perPixel, worst.refusals, (unsigned)worst.gapMs, worst.waitUs / 1000);
    CHECK(worst.refusals == 1 && worst.gapMs <= boundMs(1, 0) && worst.waitUs < 4000);

    // With the operations of the dimmer, up to 3 ms each: two more for each pass that waited for it
    worst = animations(perPixel, 3000, 3);
    printf("  with the dimmer: %d refusals, %u ms\n", worst.refusals, (unsigned)worst.gapMs);
    CHECK(worst.refusals <= 1 + 2 * 3 && worst.gapMs <= boundMs(1 + 2 * 3, 3000));
  }
  // The dimmer does not answer: 20 ms each time. No bound is computed, and the heater stays far from its 1 s
  Worst worst = animations(0.8, 20000, 3);
  printf("  a dimmer that does not answer: %u ms\n", (unsigned)worst.gapMs);
  CHECK(worst.gapMs < PROBE_SILENT_MS / 2);

  noTurns = true;
  worst = animations(0.8, 0, 0);
  noTurns = false;
  printf("  without the turns: %u ms\n", (unsigned)worst.gapMs);
  CHECK(worst.gapMs > PROBE_SILENT_MS);
  printf("the probe never starves: ok\n");
}

// Today: one loop, the drawing is over when the probe is read. Every try succeeds in the pass it is due, nobody sleeps
static void oneLoop() {
  newBus();
  now = 1000000;
  t = 1000;
  TemperatureSensor probe(PIN_MAX31865_CS);
  begin(probe);
  uint32_t readAt = 1000;
  for (int i = 0; i < 300; i++) {
    DRAWINGS[i % (sizeof(DRAWINGS) / sizeof(DRAWINGS[0]))]();
    const uint32_t ms = (uint32_t)(now / 1000);
    const bool due = ms - readAt >= SENSOR_PERIOD_MS;
    fakeProbe.bytes = 0;
    look(probe, ms);
    CHECK(fakeProbe.bytes == (due ? 4 : 0) && !spiBusWanted());
    if (due) readAt = ms;
  }
  CHECK(mutex.sleeps == 0 && readAt > 3000);
  printf("one loop: ok\n");
}

int main() {
  SPI.hook = answer;
  SPI.touched = probeCalled;
  screenTouched() = screenCalled;

  theTurns();
  refusedReading();
  everyPathGivesTheBus();
  everyDrawing();
  bandsChangeNoPixel();
  oneLoop();
  probeNeverStarves();

  CHECK(withoutLock == 0);
  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails != 0;
}
