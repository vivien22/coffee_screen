// The SPI bus of the ESP32-S3, shared by the screen and the probe of the boiler (src/hw/platform/SpiBus.h): the real drawing code and the real
// TemperatureSensor, each a task here, over a false mutex and a clock in microseconds. The control cuts into the display at any call that reaches the
// bus and goes to the end of its pass, as a task of a higher priority of the same core does.
#include <math.h>
#include <string>
#include "src/common/config/Config.h"
#include "src/hw/drivers/TemperatureSensor.h"
#include "src/hw/platform/SpiBus.h"
#include "src/hw/platform/xiao_s3/SpiBusTurns.h"
#include "src/user/display/Display.h"
#include "FakeMax31865.h"
#include "TestSupport.h"

uint16_t frameBuffer[240 * 240];

// ---------- The two tasks and their clock ----------
enum Task : uint8_t { NOBODY, DISPLAY_TASK, CONTROL_TASK };
static Task running = DISPLAY_TASK, holder = NOBODY;

static double now = 0;                       // us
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
  t = (unsigned long)(now / 1000);
}

struct FakeMutex {
  int sleeps = 0, takes = 0;
  bool sleepsForEver = false;   // the control never comes: only the time goes by

  void take() {
    spend(1);
    CHECK(holder == NOBODY);    // held by the same task: it would be blocked for good; the control never sleeps with it
    holder = running;
    takes++;
    spend(1);
  }
  bool tryTake() {
    if (holder != NOBODY) return false;
    holder = running;
    takes++;
    return true;
  }
  void give() {
    CHECK(holder == running);
    holder = NOBODY;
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
void spiBusTake() { turns.take(); }
bool spiBusTryTake(bool comesBack) { return turns.tryTake(comesBack); }
void spiBusGive() { turns.give(); }
bool spiBusWanted() { return turns.wanted(); }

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

int main() {
  SPI.hook = answer;
  SPI.touched = probeCalled;
  screenTouched() = screenCalled;

  theTurns();
  refusedReading();
  everyPathGivesTheBus();
  everyDrawing();

  CHECK(withoutLock == 0);
  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails != 0;
}
