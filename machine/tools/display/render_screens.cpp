// render_screens: draws the screens of the machine with the real display code (Display.cpp, ScreenController.cpp and their parts)
// into frame buffers and writes them as raw RGB565 files (240 x 240). tools/display/render_screens.sh turns them into PNG.
//
//   usage: render_screens <output folder>

#include <cstdio>
#include <string>
#include "src/common/config/Config.h"
#include "src/user/display/ScreenController.h"
#include "ScreenRig.h"   // the screen with the editor of the machine

uint16_t frameBuffer[240 * 240];

// The Arduino API that the display code needs is the one of the tests (test/stubs/ArduinoStubs.cpp);
// the clock of the screens is its clock
static unsigned long &now_ = stubNow;

static std::string outDir;

// Saves the frame buffer as <name>.rgb565 (little endian 16 bit pixels)
static void save(const char *name) {
  const std::string path = outDir + "/" + name + ".rgb565";
  FILE *f = fopen(path.c_str(), "wb");
  fwrite(frameBuffer, sizeof(frameBuffer), 1, f);
  fclose(f);
}

// manual: the "Manual" profile (slot 2) instead of the AUTO one (slot 0)
static Settings settings(bool manual = false) {
  Settings s = {};   // what is not set below is 0, never garbage
  s.temperature = 93;
  s.volume = 40;
  s.preinfusion = 10;
  s.preinfusionWait = 5;
  s.flush = 5;
  s.warm = 60;
  s.flowLimit = 0;
  s.loss = DEFAULT_LOSS_ML;
  s.profile = profileIndexOfSlot(manual ? 2 : 0);
  return s;
}

// A screen at rest: 92.4 degrees, heater on
static void ready(ScreenRig &sc, bool manual = false) {
  sc.begin(settings(manual));
  sc.finishWelcome();   // the start-up sequence: the picture, then the icons
  sc.showLiveTemperature(0, 92.4);
  sc.showHeaterState(true);
  now_ += 2000;
  sc.update(now_);
}

// The ring of the settings mode is drawn, the gauge up to its value. editing: the gauge of the value, else one part per parameter
static void lightRing(ScreenRig &sc, bool editing = false) {
  sc.showSettingsRing(editing);
  for (unsigned long i = 0; i < 40; i++) {
    now_ += 20;
    sc.update(now_);
  }
}

// The state is drawn, and the fades of a tag that appears (PRE, WAIT, FLUSH) are over: the picture is the settled screen
static void redraw(ScreenRig &sc) {
  now_ += 2000;
  sc.update(now_);
  for (int i = 0; i < 200 && sc.animating(); i++) {
    now_ += 20;
    sc.update(now_);
  }
}

// The pressure of an extraction as the recorder keeps it (tenths of bar, one sample every CURVE_SAMPLE_MS), from some of its points
struct Point {
  float seconds, bar;
};
static PressureCurve curveThrough(const Point *points, float seconds, uint8_t samples[CURVE_SAMPLES]) {
  PressureCurve curve;
  curve.tenths = samples;
  int i = 1;
  for (float at = CURVE_SAMPLE_MS / 1000.0f; at <= seconds; at += CURVE_SAMPLE_MS / 1000.0f) {
    while (at > points[i].seconds) i++;
    const float part = (at - points[i - 1].seconds) / (points[i].seconds - points[i - 1].seconds);
    samples[curve.count++] = (uint8_t)((points[i - 1].bar + (points[i].bar - points[i - 1].bar) * part) * 10.0f + 0.5f);
  }
  curve.total = curve.count;
  return curve;
}

// A usual one: the pre-infusion, the wait, 9 bar, the stop at 31 s, then the pressure that falls
static PressureCurve usualCurve() {
  static const Point POINTS[] = {{0, 0}, {2, 1.7f}, {4, 2.3f}, {5, 2.2f}, {7, 1.3f}, {9, 1.0f}, {11, 4.6f}, {12.5f, 7.6f}, {14, 9.0f},
                                 {20, 8.8f}, {31, 8.3f}, {32, 3.5f}, {33, 1.0f}, {34, 0}};
  static uint8_t samples[CURVE_SAMPLES];
  return curveThrough(POINTS, 34, samples);
}

// The tank runs dry at 17 s: the pressure falls, the machine waits
static PressureCurve dryCurve() {
  static const Point POINTS[] = {{0, 0}, {2, 1.7f}, {4, 2.3f}, {5, 2.2f}, {7, 1.3f}, {9, 1.0f}, {11, 4.6f}, {12.5f, 7.6f}, {14, 9.0f},
                                 {17, 8.9f}, {19, 0.6f}, {20, 0}, {25, 0}};
  static uint8_t samples[CURVE_SAMPLES];
  return curveThrough(POINTS, 25, samples);
}

// What the profile asked for, as "Adaptive" gives it: nothing while the flow is regulated (the filling, the soak until 3.5 bar), the ramp to
// 9 bar in 3 s, 9 bar held for 5 s, then a flow again (9 bar is only its ceiling: no setpoint)
static const uint8_t *adaptiveSetpoints() {
  static const Point POINTS[] = {{0, 0}, {10.4f, 0}, {10.5f, 3.5f}, {13.5f, 9.0f}, {18.6f, 9.0f}, {18.7f, 0}, {34, 0}};
  static uint8_t samples[CURVE_SAMPLES];
  return curveThrough(POINTS, 34, samples).tenths;
}

// The graph in live that an extraction shows from its start to its stop (the pressure transducer is there), after that many seconds of the
// first 30, which the width stands for; then the settled screen, the arc at its place too
static void drawLiveGraph(ScreenRig &sc, float seconds, const uint8_t *setpoints = nullptr, PressureCurve curve = usualCurve()) {
  curve.setpoints = setpoints;
  curve.count = (uint8_t)(seconds * 1000.0f / CURVE_SAMPLE_MS);
  curve.total = 60;
  sc.showPressure(now_, true, true, curve.tenths[curve.count - 1] / 10.0f, true);
  for (int i = 0; i < 100; i++) {   // (the graph comes by parts, the arc by steps)
    now_ += 20;
    sc.showPressureGraph(curve);
    sc.update(now_);
  }
  redraw(sc);
}

// The pump gives all it can, the pressure stays far under the one asked
static PressureCurve weakCurve() {
  static const Point POINTS[] = {{0, 0}, {9, 0.9f}, {13, 3.0f}, {18, 3.4f}, {31, 2.6f}, {34, 0}};
  static uint8_t samples[CURVE_SAMPLES];
  return curveThrough(POINTS, 34, samples);
}

static Verdict verdict(Verdict::Speed speed, uint16_t rateHundredths, bool lowPressure = false) {
  Verdict v;
  v.speed = speed;
  v.rateHundredths = rateHundredths;
  v.lowPressure = lowPressure;
  return v;
}

// The coffee #8 of 2026-12-29 ("Adaptive"), ended by the 80 s of its last phase: its curve is full at 90 s
static PressureCurve lateCurve(bool weak) {
  static const Point POINTS[] = {{0, 0}, {5, 0.5f}, {7, 2}, {9, 6.5f}, {10.5f, 9.3f}, {16, 9.0f}, {28, 4.6f}, {29, 2}, {34, 5.5f}, {40, 8.6f}, {45, 9.7f}, {52, 9.0f}, {68, 8.8f}, {78, 7}, {90, 4}};
  static const Point WEAK[] = {{0, 0}, {5, 0.4f}, {10, 2.8f}, {16, 3.4f}, {40, 3.0f}, {90, 2.2f}};
  static const Point ASKED[] = {{0, 0}, {10, 0}, {10.1f, 4}, {12.5f, 9}, {17, 9}, {17.1f, 0}, {90, 0}};
  static uint8_t samples[CURVE_SAMPLES], setpoints[CURVE_SAMPLES];
  PressureCurve curve = curveThrough(weak ? WEAK : POINTS, 90, samples);
  curve.setpoints = curveThrough(ASKED, 90, setpoints).tenths;
  return curve;
}

// Such a coffee has the tag TIME: over its result, or recalled (past)
static void endedOnTime(const char *name, bool lowPressure, bool past) {
  ScreenRig sc;
  Settings s = settings();
  for (uint8_t i = 0; i < profileCount(); i++) {
    if (std::string(profileAt(i).shortName) == "Adaptive") s.profile = i;
  }
  sc.begin(s);
  sc.finishWelcome();
  sc.showLiveTemperature(0, 87.0);
  sc.showHeaterState(true);
  now_ += 2000;
  sc.update(now_);

  const Verdict v = verdict(Verdict::SLOW, 53, lowPressure);
  sc.showVolumeInGrams(true);
  if (past) {
    sc.showPastCoffee(469, 97, true, 8, "Adaptive", v, true);
  } else {
    sc.showExtractionStarted();
    sc.showExtractionProgress(469, 97, true);
    sc.showVerdict(v, true);
  }
  sc.showPressureGraph(lateCurve(lowPressure));
  redraw(sc);
  save(name);
}

// A result with its scale, weighed
static void result(const char *name, uint16_t tenths, uint16_t seconds, const Verdict &v, PressureCurve curve) {
  ScreenRig sc;
  ready(sc);
  sc.showExtractionStarted();
  sc.showVolumeInGrams(true);
  sc.showExtractionProgress(tenths, seconds);
  sc.showVerdict(v, true);
  curve.setpoints = adaptiveSetpoints();
  sc.showPressureGraph(curve);
  redraw(sc);
  save(name);
}

int main(int argc, char **argv) {
  outDir = argc > 1 ? argv[1] : ".";

  // The welcome picture: shown at start-up and, in the standby, in place of the screen (begin() draws it)
  { ScreenRig sc; sc.begin(settings()); save("welcome"); }

  { ScreenRig sc; ready(sc); save("auto-ready"); }

  { ScreenRig sc; ready(sc); sc.showExtractionStarted(); sc.showPreinfusion(73, 3); sc.showWaterSent(33); drawLiveGraph(sc, 3); save("auto-preinfusion"); }
  { ScreenRig sc; ready(sc); sc.showExtractionStarted(); sc.showPreinfusionWait(3, 4); sc.showWaterSent(40); drawLiveGraph(sc, 5); save("auto-wait"); }
  { ScreenRig sc; ready(sc); sc.showExtractionStarted(); sc.showExtractionProgress(263, 19); sc.showWaterSent(76); drawLiveGraph(sc, 19); save("auto-running"); }
  // The same without the pressure transducer: the temperature row stays
  { ScreenRig sc; ready(sc); sc.showExtractionStarted(); sc.showExtractionProgress(263, 19); sc.showWaterSent(76);
    for (int i = 0; i < 100; i++) { now_ += 20; sc.update(now_); }
    redraw(sc); save("no-transducer"); }
  { ScreenRig sc; ready(sc); sc.showExtractionStarted(); sc.showExtractionProgress(401, 31); sc.showVerdict(verdict(Verdict::NORMAL, 135), true);
    PressureCurve curve = usualCurve(); curve.setpoints = adaptiveSetpoints(); sc.showPressureGraph(curve); redraw(sc); save("auto-result"); }
  // The other words of the scale on the ring, each at its place
  result("result-slow", 502, 65, verdict(Verdict::SLOW, 88), usualCurve());
  result("result-fast", 481, 31, verdict(Verdict::FAST, 234, true), weakCurve());
  result("result-low-pressure", 481, 38, verdict(Verdict::NORMAL, 141, true), weakCurve());
  result("result-slow-low-pressure", 481, 62, verdict(Verdict::SLOW, 80, true), weakCurve());
  // A coffee that the duration of its last phase ended, before its target: the tag TIME
  endedOnTime("result-time", false, false);
  endedOnTime("result-time-low-pressure", true, false);
  endedOnTime("past-coffee-time", false, true);
  // The usual one 1 s after its stop: the last drops are counted, the tail grows with the dot at its tip and the arc closes
  { ScreenRig sc; ready(sc); sc.showExtractionStarted(); sc.showExtractionProgress(401, 31);
    sc.showWaterSent(85); sc.closeArc(0, STOP_SETTLE_MS); sc.closeArc(1000, STOP_SETTLE_MS);
    PressureCurve curve = usualCurve(); curve.setpoints = adaptiveSetpoints(); curve.count -= 4; sc.showPressureGraph(curve);
    for (int i = 0; i < 100; i++) { now_ += 20; sc.update(now_); }   // (the arc comes by steps)
    redraw(sc); save("auto-result-tail"); }
  // The same coffee shown again later: its number in the journal and its profile over the graph
  { ScreenRig sc; ready(sc); sc.showVolumeInGrams(true); sc.showPastCoffee(364, 31, true, 245, "Ascaso", verdict(Verdict::NORMAL, 122));
    PressureCurve curve = usualCurve(); sc.showPressureGraph(curve); redraw(sc); save("past-coffee"); }
  { ScreenRig sc; ready(sc); sc.showExtractionStarted(); sc.showFlush(401, 4, true, true); sc.showArcProgress(0.2f); redraw(sc); save("auto-flushing"); }
  { ScreenRig sc; ready(sc); sc.showFlushStarted(false); sc.showFlush(165, 3, true, true); sc.showArcProgress(0.54f); redraw(sc); save("flush-from-rest"); }
  // The level of the tank in the drop, with its sensor: the percentage, or the drop that fills
  for (int16_t look : {WATER_LOOK_NUMBER, WATER_LOOK_FILL}) {
    ScreenRig sc;
    ready(sc);
    Settings withLook = settings();
    withLook.waterLook = look;
    sc.applySettings(withLook);
    sc.showWaterLevel(72);
    redraw(sc);
    save(look == WATER_LOOK_FILL ? "water-filling" : "water-number");
  }
  // Weighed by the scale: the volume is in g
  { ScreenRig sc; ready(sc); sc.showVolumeInGrams(true); sc.showExtractionStarted(); sc.showExtractionProgress(314, 24); sc.showWeight(314);
    sc.showWaterSent(50); sc.showCupWeight(0); sc.showCupWeight(314);   // (the first drops after 50 ml)
    drawLiveGraph(sc, 24); save("auto-running-weighed"); }
  { ScreenRig sc; ready(sc); sc.showVolumeInGrams(true); sc.showWeight(-1523); redraw(sc); save("scale-negative"); }

  // The scale connects: its battery first
  { ScreenRig sc; ready(sc); sc.showScaleBattery(80); redraw(sc); save("scale-battery"); }

  // Settings mode: the navigation (the part of the parameter in the ring), or the edit (the gauge of its value) where a value was turned
  { ScreenRig sc; ready(sc); sc.setSettingsMode(true); sc.selectNextParameter(); redraw(sc); lightRing(sc); save("set-preinfusion"); }
  // The two first notches of the pre-infusion: "Off" (0) and "Auto" (PREINFUSION_AUTO), from the 10 ml of settings()
  { ScreenRig sc; ready(sc); sc.setSettingsMode(true); sc.selectNextParameter(); redraw(sc); sc.adjustActiveParameter(-11); redraw(sc); lightRing(sc, true); save("set-preinfusion-off"); }
  { ScreenRig sc; ready(sc); sc.setSettingsMode(true); sc.selectNextParameter(); redraw(sc); sc.adjustActiveParameter(-10); redraw(sc); lightRing(sc, true); save("set-preinfusion-auto"); }
  { ScreenRig sc; ready(sc); sc.setSettingsMode(true); sc.selectNextParameter(); sc.selectNextParameter(); redraw(sc); lightRing(sc); save("set-warm"); }
  { ScreenRig sc; ready(sc); sc.setSettingsMode(true); for (int i = 0; i < 3; i++) sc.selectNextParameter(); sc.adjustActiveParameter(25); redraw(sc); lightRing(sc, true); save("set-flow-limit"); }
  // The pressure "Flat" holds (the profile of the slot 6): the same tag LIMIT, in bar
  { ScreenRig sc; Settings s = settings(); s.profile = profileIndexOfSlot(6); s.pressureBar = 6; sc.begin(s); sc.finishWelcome();
    sc.showLiveTemperature(0, 92.4); sc.showHeaterState(true); now_ += 2000; sc.update(now_);
    sc.setSettingsMode(true); for (int i = 0; i < 4; i++) sc.selectNextParameter(); redraw(sc); lightRing(sc); save("set-pressure"); }
  { ScreenRig sc; ready(sc); sc.setSettingsMode(true); for (int i = 0; i < 4; i++) sc.selectNextParameter(); redraw(sc); lightRing(sc); save("set-wait"); }
  { ScreenRig sc; ready(sc); sc.setSettingsMode(true); for (int i = 0; i < 5; i++) sc.selectNextParameter(); redraw(sc); lightRing(sc); save("set-flush"); }
  { ScreenRig sc; ready(sc); sc.setSettingsMode(true); for (int i = 0; i < 6; i++) sc.selectNextParameter(); redraw(sc); lightRing(sc); save("set-temperature"); }
  { ScreenRig sc; ready(sc); sc.showExtractionStarted(); sc.showExtractionProgress(382, 27); sc.showWaterSent(88); redraw(sc);
    sc.offerCalibration(38); sc.setSettingsMode(true); sc.selectNextParameter(); redraw(sc); lightRing(sc); save("set-calibration"); }
  { ScreenRig sc; ready(sc); sc.setSettingsMode(true); sc.adjustActiveParameter(5); redraw(sc); lightRing(sc, true); save("set-volume"); }

  // The "Manual" profile: its graph in live as for the others, 14 s of the first 30; no arc, no setpoint
  { ScreenRig sc; ready(sc, true); sc.showExtractionStarted(); sc.showExtractionProgress(184, 14);
    drawLiveGraph(sc, 14); save("manual-running"); }

  // Errors
  { ScreenRig sc; ready(sc); sc.showTemperatureError(); redraw(sc); save("error-temperature"); }
  { ScreenRig sc; ready(sc); sc.showExtractionStarted(); sc.showExtractionProgress(123, 25); sc.showWaterSent(60);
    drawLiveGraph(sc, 25, nullptr, dryCurve());
    sc.showNoWater(true); redraw(sc); save("error-no-water"); }   // the drop is hidden (first half of the blinking)

  // Steaming mode: the temperature alone, large digits (live temperature, then the setpoint just set)
  { ScreenRig sc; ready(sc); sc.enterSteaming(); sc.showLiveTemperature(now_, 131.0); redraw(sc); save("steaming"); }
  { ScreenRig sc; ready(sc); sc.enterSteaming(); sc.showLiveTemperature(now_, 96.4); redraw(sc); save("steaming-heating"); }
  { ScreenRig sc; ready(sc); sc.enterSteaming(); sc.showTemperatureError(); redraw(sc); save("steaming-error"); }
  { ScreenRig sc; ready(sc); sc.enterSteaming(); sc.leaveSteaming(true); sc.showLiveTemperature(now_, 118.0); redraw(sc); save("cooldown"); }

  // The choice of the profile at rest (variant B of the previews): a turn replaces the whole screen (backlight fade) by the profile screen;
  // the next turn fades the name only (in the middle of that fade, then settled)
  {
    ScreenRig sc; ready(sc); sc.selectProfile(1); sc.selectProfile(1);   // opens, then the next profile
    for (int i = 0; i < 40; i++) { now_ += 20; sc.update(now_); }
    save("profile-bloom");        // (800 ms later: the turn below is not a quick one, it fades)
    sc.selectProfile(-1);   // a turn the other way: back to Ascaso
    for (int i = 0; i < 6; i++) { now_ += 20; sc.update(now_); }
    save("profile-fade");
    for (int i = 0; i < 40; i++) { now_ += 20; sc.update(now_); }
    save("profile-ascaso");
  }

  // The pressure transducer (PRESSURE_SENSOR). An extraction whose profile asks for a pressure: its setpoint in grey under the line
  { ScreenRig sc; ready(sc); sc.showExtractionStarted(); sc.showExtractionProgress(263, 19); sc.showWaterSent(76);
    drawLiveGraph(sc, 19, adaptiveSetpoints()); save("extraction-live"); }
  // A warm up of the cup: the temperature row, as at rest, whatever the pressure
  { ScreenRig sc; ready(sc); sc.showExtractionStarted(); sc.showWarm(263, 9); sc.showArcProgress(0.44f);
    sc.showPressure(now_, true, false, 1.2f, true); redraw(sc); save("warming"); }
  // The pressure of the steaming screen and of its cooldown
  { ScreenRig sc; ready(sc); sc.enterSteaming(); sc.showLiveTemperature(now_, 131.0); redraw(sc);
    sc.showPressure(now_, true, false, 1.9f, true); redraw(sc); save("steaming-pressure");
    sc.leaveSteaming(true); sc.showLiveTemperature(now_, 118.0); redraw(sc); save("cooldown-pressure"); }

  return 0;
}
