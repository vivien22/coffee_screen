// The compact top of the screen (pressure transducer, branch pressure): during an extraction the pressure row (gauge) and the small
// temperature row replace the thermometer and the temperature, at rest the usual screen comes back. Property: whatever the history (the
// pressure, the temperature, a probe fault, the heater, the layout going in and out), the picture is the one a fresh screen draws for the
// final state. The real ScreenController and Display.cpp draw into the frame buffer of the GFX stub.
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "src/common/config/Config.h"
#include "src/user/display/ScreenController.h"
#include "ScreenRig.h"   // the screen with the editor of the machine
#include "ScreenControllerTestAccess.h"   // drawNewScreen() (a fresh profile screen), durationSizeFor()
#include "src/user/display/Layout.h"
#include "TestSupport.h"

uint16_t frameBuffer[240 * 240];

static Settings settings() {
  Settings s = {}; s.profile = profileIndexOfSlot(0);
  s.temperature = 93; s.volume = 40; s.preinfusion = 10; s.preinfusionWait = 5; s.flush = 5; s.flowLimit = 0;
  s.loss = DEFAULT_LOSS_ML; s.steamingTemperature = 135;
  return s;
}

static void run(ScreenRig &sc, int passes) {
  for (int i = 0; i < passes; i++) {
    t += 10;
    sc.update(t);
  }
}

static void settle(ScreenRig &sc) {
  for (int i = 0; i < 300 && sc.animating(); i++) run(sc, 1);
  run(sc, 5);
}

// Only the inside of the ring of the progress arc counts (the ring is not part of this test)
typedef std::vector<uint16_t> Picture;
static Picture snapshot() {
  Picture p(frameBuffer, frameBuffer + 240 * 240);
  for (int y = 0; y < 240; y++)
    for (int x = 0; x < 240; x++) {
      const int dx = x - 120, dy = y - 120;
      if (dx * dx + dy * dy > 110 * 110) p[y * 240 + x] = 0;
    }
  return p;
}

static int differences(const Picture &a, const Picture &b) {
  int n = 0;
  for (size_t i = 0; i < a.size(); i++) n += a[i] != b[i];
  return n;
}

// The rows of the compact top stay inside the radius 100 of the content (the ring of the arc starts at 112)
static int litOutside() {
  int n = 0;
  for (int y = COMPACT_ZONE_Y; y < COMPACT_ZONE_Y + COMPACT_ZONE_HEIGHT; y++)   // the rows (above them: the end of the ring at 12 o'clock)
    for (int x = 0; x < 240; x++) {
      const int dx = x - 120, dy = y - 120;
      if (dx * dx + dy * dy > 100 * 100 && dx * dx + dy * dy < 112 * 112 && frameBuffer[y * 240 + x] != COLOR_BG) {
        if (n++ < 3) printf("lit at x %d y %d\n", x, y);
      }
    }
  return n;
}

struct State {
  bool extracting = false;
  float bar = 0.0f;
  bool valid = true;
  double celsius = 92.4;
  bool error = false;
  bool heater = true;
};

// A fresh screen in the state: what the incremental drawing must give
static Picture fresh(const State &s) {
  ScreenRig sc;
  sc.begin(settings());
  sc.finishWelcome();
  sc.showExtractionStarted();
  sc.showExtractionProgress(26, 19);
  if (s.error) sc.showTemperatureError(); else sc.showLiveTemperature(t, s.celsius);
  sc.showHeaterState(s.heater);
  sc.showPressure(t, true, s.extracting, s.bar, s.valid);
  run(sc, 1);
  settle(sc);
  return snapshot();
}

int main() {
  srand(7);

  // ---- the layouts: compact while something runs, the usual one at rest; the rows inside the round screen
  {
    ScreenRig sc;
    sc.begin(settings());
    sc.finishWelcome();
    sc.showLiveTemperature(t, 92.4);
    sc.showHeaterState(true);
    sc.showExtractionStarted();
    sc.showExtractionProgress(26, 19);
    // the widest pressure texts: from 10.0 to 12.9 bar (the most the transducer reads), with their tenths
    for (int tenths = 100; tenths <= 129; tenths++) {
      t += 600;
      sc.showPressure(t, true, true, tenths / 10.0f, true);
      run(sc, 1);
      settle(sc);
      CHECK(sc.compact());
      CHECK(litOutside() == 0);
    }
    sc.showPressure(t, true, false, 0.0f, true);
    CHECK(!sc.compact());
    sc.showPressure(t, false, true, 0.0f, true);   // no transducer: never compact
    CHECK(!sc.compact());
  }

  // ---- random histories against a fresh drawing
  for (int round = 0; round < 150; round++) {
    ScreenRig sc;
    sc.begin(settings());
    sc.finishWelcome();
    sc.showExtractionStarted();
    sc.showExtractionProgress(26, 19);
    State s;
    for (int step = 0; step < 30; step++) {
      // a change of one thing at a time, PRESSURE_DISPLAY_MS and TEMPERATURE_DISPLAY_MS apart (each is drawn)
      t += 600;
      switch (rand() % 6) {
        case 0: s.extracting = !s.extracting; break;
        case 1: s.bar = (rand() % 130) / 10.0f - 0.5f; s.valid = true; break;
        case 2: s.valid = !s.valid; break;
        case 3: s.celsius = 85.0 + (rand() % 300) / 10.0; s.error = false; break;
        case 4: s.error = !s.error; break;
        default: s.heater = !s.heater; break;
      }
      if (s.error) sc.showTemperatureError(); else sc.showLiveTemperature(t, s.celsius);
      sc.showHeaterState(s.heater);
      sc.showPressure(t, true, s.extracting, s.bar, s.valid);
      run(sc, 1);
    }
    settle(sc);
    const Picture incremental = snapshot();
    const int diff = differences(incremental, fresh(s));
    if (diff != 0) {
      const Picture ref = fresh(s);
      for (size_t i = 0; i < ref.size(); i++) if (ref[i] != incremental[i]) printf("  x %d y %d: %04x instead of %04x\n", (int)(i % 240), (int)(i / 240), incremental[i], ref[i]);
      printf("round %d: %d pixels differ (extracting %d, %.1f bar valid %d, %.1f C error %d, heater %d)\n", round, diff,
             s.extracting, s.bar, s.valid, s.celsius, s.error, s.heater);
    }
    CHECK(diff == 0);
  }

  // ---- the steaming screen: the pressure under STEAM, drawn again when it changes and as a fresh screen draws it
  {
    ScreenRig sc;
    sc.begin(settings());
    sc.finishWelcome();
    sc.showLiveTemperature(t, 131.0);
    sc.showHeaterState(true);
    sc.enterSteaming();
    settle(sc);
    sc.showPressure(t, true, false, 12.0f, true);
    run(sc, 1);
    t += 600;
    sc.showPressure(t, true, false, 1.9f, true);
    run(sc, 1);
    settle(sc);
    CHECK(!sc.compact());
    const Picture incremental = snapshot();

    ScreenRig ref;
    ref.begin(settings());
    ref.finishWelcome();
    ref.showLiveTemperature(t, 131.0);
    ref.showHeaterState(true);
    ref.enterSteaming();
    ref.showPressure(t, true, false, 1.9f, true);
    settle(ref);
    CHECK(differences(incremental, snapshot()) == 0);
  }

  // ---- the blinking of the settings mode (not the compact top, but the same property): hidden = the row is gone (the background),
  // shown again = what a fresh screen draws, for each parameter and after turns made while hidden
  // turnAt: the turn made in the fade out, while hidden and in the fade in; the comparison is made at the natural end of a fade in
  for (int parameter = 0; parameter < 4; parameter++)
  for (int turnAt : {3, 12, 30, 60, 70}) {
    ScreenRig sc;
    sc.begin(settings());
    sc.finishWelcome();
    sc.showLiveTemperature(t, 92.4);
    sc.showHeaterState(true);
    run(sc, 1);
    settle(sc);
    const Picture rest = snapshot();
    for (int i = 0; i < parameter; i++) sc.selectNextParameter();
    settle(sc);
    sc.setSettingsBlink(true);
    int hiddenSeen = 0;
    for (int i = 0; i < 300; i++) {
      run(sc, 1);
      if (sc.settingsRowHidden()) {
        hiddenSeen++;
        if (hiddenSeen == turnAt) sc.adjustActiveParameter(1);   // a turn while it blinks: shown at once with the new value
      }
    }
    CHECK(hiddenSeen > 0);
    while (sc.settingsRowHidden()) run(sc, 1);
    settle(sc);
    const Picture shown = snapshot();
    // the reference: the same parameter selected and set, no blinking
    ScreenRig ref;
    ref.begin(settings());
    ref.finishWelcome();
    ref.showLiveTemperature(t, 92.4);
    ref.showHeaterState(true);
    run(ref, 1);
    for (int i = 0; i < parameter; i++) ref.selectNextParameter();
    if (hiddenSeen >= turnAt) ref.adjustActiveParameter(1);
    settle(ref);
    const int diff = differences(shown, snapshot());
    if (diff) printf("settings blink, parameter %d: %d pixels differ\n", parameter, diff);
    CHECK(diff == 0);
    (void)rest;
  }

  // ---- the "Time" profile: the volume large at rest, the duration while it is set (settings mode): the incremental drawing
  // equals a fresh one
  {
    Settings timed = settings();
    timed.profile = profileIndexOfSlot(3);
    timed.timeSeconds = 30;
    const int turns[] = {-25, 4, 1, 85, 5, -21, -90};
    int total = timed.timeSeconds;
    ScreenRig sc;
    sc.begin(timed);
    sc.finishWelcome();
    sc.showLiveTemperature(t, 92.4);
    sc.showHeaterState(true);
    run(sc, 1);
    settle(sc);
    for (int turn : turns) {
      sc.adjustActiveParameter(turn);
      total = constrain(total + turn, TIME_MIN_SECONDS, TIME_MAX_SECONDS);
      settle(sc);
      const Picture incremental = snapshot();
      Settings now = timed;
      now.timeSeconds = (int16_t)total;
      ScreenRig ref;
      ref.begin(now);
      ref.finishWelcome();
      ref.showLiveTemperature(t, 92.4);
      ref.showHeaterState(true);
      settle(ref);
      const int diff = differences(incremental, snapshot());
      if (diff) printf("time %d s: %d pixels differ\n", total, diff);
      CHECK(diff == 0);
    }
    // into the settings mode and out of it: the two rows change size, and come back to what they were
    const Picture atRest = snapshot();
    for (int when : {1, 100, 700, 1300}) {
      sc.setSettingsMode(true); sc.setSettingsBlink(true);
      CHECK(durationSizeFor(sc, PARAMETER_VOLUME) == TEXT_SIZE_LARGE);
      run(sc, when);
      sc.setSettingsMode(false);
      CHECK(durationSizeFor(sc, PARAMETER_VOLUME) == TEXT_SIZE_SMALL);
      settle(sc);
      CHECK(differences(atRest, snapshot()) == 0);
    }
  }

  // ---- the profile screen (not the compact top, the same property): turns at any moment, in the middle of the fades of the name; once
  // settled the picture is what a fresh profile screen of the last profile gives (backlight fades are off in this test: drawn at once)
  for (int round = 0; round < 60; round++) {
    ScreenRig sc;
    sc.begin(settings());
    sc.finishWelcome();
    sc.showLiveTemperature(t, 92.4);
    sc.showHeaterState(true);
    run(sc, 1);
    settle(sc);
    sc.selectProfile(1);
    const int turns = rand() % 6;
    for (int k = 0; k < turns; k++) {
      run(sc, rand() % 70);
      sc.selectProfile(rand() % 2 ? 1 : -1);
    }
    settle(sc);
    CHECK(sc.profileScreen());
    const Picture incremental = snapshot();
    drawNewScreen(sc);   // a fresh profile screen of the same profile
    const int diff = differences(incremental, snapshot());
    if (diff) printf("profile screen, round %d (%d turns): %d pixels differ\n", round, turns, diff);
    CHECK(diff == 0);
  }

  if (fails == 0) {
    printf("test_compact: ALL OK\n");
  }
  return fails;
}
