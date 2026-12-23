// The heater dot in the steaming mode: next to the thermometer, as in the other modes, it follows the heater (it blinks with it) and it
// stays whole when the steaming temperature is drawn again (the zone of that temperature reaches the edge of the dot). The real
// Then the pressure of that screen, in the place of STEAM or, in the cooldown, over the volutes. The real
// ScreenController and Display.cpp draw into the frame buffer of the GFX stub.
#include <cstdio>
#include <vector>
#include "src/common/config/Config.h"
#include "src/user/display/ScreenController.h"
#include "ScreenRig.h"   // the screen with the editor of the machine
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

typedef std::vector<uint16_t> Picture;
static Picture snapshot() { return Picture(frameBuffer, frameBuffer + 240 * 240); }

// The brightest pixel of the steaming temperature (its zone): the text at full brightness is COLOR_TEXT; the green channel tells how bright
static const int COLOR_TEXT_LEVEL = (COLOR_TEXT >> 5) & 0x3F;
static int brightestIn() {
  int best = 0;
  for (int y = STEAM_ZONE_Y; y < STEAM_ZONE_Y + STEAM_ZONE_HEIGHT; y++)
    for (int x = STEAM_ZONE_X + 2; x < STEAM_ZONE_X + STEAM_ZONE_WIDTH; x++) {
      const int g = (frameBuffer[y * 240 + x] >> 5) & 0x3F;
      if (g > best) best = g;
    }
  return best;
}

// The screen of the same state drawn whole: the standby picture, then the screen again (the picture of the screen is put back after)
static Picture completeRedraw(ScreenRig &sc) {
  const Picture before = snapshot();
  sc.enterStandby();
  sc.leaveStandby();
  for (int i = 0; i < 300 && sc.animating(); i++) run(sc, 1);
  run(sc, 3);
  const Picture whole = snapshot();
  for (int i = 0; i < 240 * 240; i++) frameBuffer[i] = before[i];
  return whole;
}

// The ink of the dot: the pixels of its 9 x 9 box that are not the background
static int dotInk(int cx, int cy) {
  int n = 0;
  for (int y = cy - 4; y <= cy + 4; y++)
    for (int x = cx - 4; x <= cx + 4; x++)
      if (frameBuffer[y * 240 + x] != COLOR_BG) n++;
  return n;
}

// The rows of the texts of the steaming screen: the place of STEAM, and over the volutes
static Picture rows(int from, int to) { return Picture(frameBuffer + from * 240, frameBuffer + to * 240); }
static Picture tagRows() { return rows(STEAM_PRESSURE_BASELINE - COMPACT_ROW_TOP, STEAM_TAG_ZONE_Y + STEAM_TAG_ZONE_HEIGHT + 1); }
static Picture topRows() { return rows(24, STEAM_WISPS_Y); }

// Whatever the states passed over (setpoint, ERR, cooldown, "--", the transducer coming and going), the screen is the one a complete
// drawing gives: STEAM without a pressure, the pressure in its place, COOLDOWN with the pressure over the volutes.
static void pressure() {
  ScreenRig sc;
  sc.begin(settings());
  sc.finishWelcome();
  sc.showLiveTemperature(t, 96.4);
  sc.showPressure(t, false, false, 0.0f, false);
  settle(sc);
  sc.enterSteaming();
  settle(sc);
  const Picture steam = tagRows(), empty = topRows();
  sc.leaveSteaming(true);
  settle(sc);
  const Picture cooldown = tagRows();
  CHECK(topRows() == empty && steam != cooldown);
  CHECK(empty == Picture(empty.size(), COLOR_BG));

  int seen[3] = {0, 0, 0};   // steaming with a pressure, without, cooldown with a pressure
  bool present = false, error = false;
  double celsius = 96.4;
  for (int i = 0; i < 1500; i++) {
    t += rand() % 700;
    const float bar = (rand() % 130) / 10.0f;
    switch (rand() % 8) {
      case 0: if (sc.steaming()) sc.leaveSteaming(true); break;
      case 1: if (!sc.steaming()) sc.enterSteaming(); break;
      case 2: if (sc.steaming()) sc.adjustActiveParameter(rand() % 2 ? 1 : -1); break;
      case 3: error = true; sc.showTemperatureError(); break;
      case 4: error = false; celsius = 80 + rand() % 60; sc.showLiveTemperature(t, celsius); break;
      case 5: if (rand() % 6 == 0) present = !present; break;
      case 6:
        if (rand() % 4 == 0) {   // back to the brewing: nothing of the steaming screen is left
          if (sc.steaming()) sc.leaveSteaming(); else sc.endCooldown();
          settle(sc);
          const Picture brewing = snapshot();
          CHECK(completeRedraw(sc) == brewing);
          sc.enterSteaming();
        }
        break;
    }
    sc.showPressure(t, present, false, bar, rand() % 5 > 0);
    run(sc, rand() % 4);   // the next change may come during a fade
    if (rand() % 3) continue;

    // The setpoint has had its time and the last temperature is given again, as on every pass of the machine (its display is throttled)
    settle(sc);
    t += STEAM_SETPOINT_SHOW_MS;
    run(sc, 1);
    settle(sc);
    if (!error) sc.showLiveTemperature(t, celsius);
    settle(sc);
    const Picture shown = snapshot();
    if (sc.steaming()) {
      CHECK(topRows() == empty);
      CHECK((tagRows() == steam) == !present);
    } else {
      CHECK(tagRows() == cooldown);
      CHECK((topRows() == empty) == !present);
    }
    seen[sc.steaming() ? !present : 2] += sc.steaming() || present;
    CHECK(completeRedraw(sc) == shown);
  }
  CHECK(seen[0] > 20 && seen[1] > 20 && seen[2] > 20);
}

int main() {
  ScreenRig sc;
  sc.begin(settings());
  sc.finishWelcome();
  sc.showLiveTemperature(t, 92.4);
  sc.showHeaterState(false);
  run(sc, 3);
  sc.show();
  settle(sc);

  sc.enterSteaming();
  settle(sc);
  CHECK(sc.steaming());
  const int off = dotInk(STEAM_DOT_X, STEAM_DOT_Y);   // the background around (maybe the edge of the icon), without the dot

  // the heater goes on: the dot appears; off: it goes
  sc.showHeaterState(true);
  run(sc, 3);
  const int on = dotInk(STEAM_DOT_X, STEAM_DOT_Y);
  CHECK(on > off + 20);
  sc.showHeaterState(false);
  run(sc, 3);
  CHECK(dotInk(STEAM_DOT_X, STEAM_DOT_Y) == off);

  // it blinks with the heater, and the temperature drawn again (one, two and three digits, ERR) never leaves it cut
  const double temperatures[] = {95.0, 101.0, 99.0, 134.6, 135.2, 8.0, 140.0};
  for (int i = 0; i < 7; i++) {
    sc.showHeaterState(true);
    t += 1100;
    sc.showLiveTemperature(t, temperatures[i]);
    run(sc, 3);
    CHECK(dotInk(STEAM_DOT_X, STEAM_DOT_Y) == on);
  }
  sc.showTemperatureError();
  run(sc, 3);
  CHECK(dotInk(STEAM_DOT_X, STEAM_DOT_Y) == on);
  t += 1100;
  sc.showLiveTemperature(t, 136.0);
  run(sc, 3);
  CHECK(dotInk(STEAM_DOT_X, STEAM_DOT_Y) == on);

  // the place of the dot of the other modes stays empty in the steaming mode
  CHECK(dotInk(TEMPERATURE_DOT_X, TEMPERATURE_DOT_Y) == 0);

  // ---- setting the temperature fades as a change of parameter does: the first turn fades the measured temperature out and the setpoint in,
  // the next turns change the number, and the measured temperature comes back with a fade after STEAM_SETPOINT_SHOW_MS
  sc.showHeaterState(true);
  t += 1100;
  sc.showLiveTemperature(t, 128.0);
  run(sc, 3);
  const Picture measured = snapshot();
  CHECK(!sc.animating());
  CHECK(sc.adjustActiveParameter(1));                  // 135 -> 136: the setpoint is shown
  CHECK(sc.animating());
  run(sc, 4);                                          // within the fade out: the number is darker than the text
  CHECK(brightestIn() < COLOR_TEXT_LEVEL);
  CHECK(sc.adjustActiveParameter(1));                  // 137, during the fade: no new fade, the number follows
  for (int i = 0; i < 100 && sc.animating(); i++) run(sc, 1);
  CHECK(!sc.animating());
  run(sc, 3);
  CHECK(brightestIn() == COLOR_TEXT_LEVEL);            // at full brightness at the end
  CHECK(dotInk(STEAM_DOT_X, STEAM_DOT_Y) == on);       // the dot is whole
  const Picture setpoint = snapshot();
  CHECK(setpoint != measured);
  CHECK(completeRedraw(sc) == setpoint);               // the setpoint 137, as a complete redraw shows it
  // the next turn changes the number without a fade
  CHECK(sc.adjustActiveParameter(1));
  CHECK(!sc.animating());
  run(sc, 3);
  // after STEAM_SETPOINT_SHOW_MS without a turn the measured temperature comes back, with a fade
  for (int i = 0; i < (int)(STEAM_SETPOINT_SHOW_MS / 10) + 5 && !sc.animating(); i++) run(sc, 1);
  CHECK(sc.animating());
  for (int i = 0; i < 100 && sc.animating(); i++) run(sc, 1);
  run(sc, 3);
  CHECK(snapshot() == measured);                       // the measured temperature (128) again, as before the turn
  CHECK(dotInk(STEAM_DOT_X, STEAM_DOT_Y) == on);

  // back to the brewing: the dot is at its usual place again
  sc.leaveSteaming();
  settle(sc);
  CHECK(!sc.steaming());
  CHECK(dotInk(TEMPERATURE_DOT_X, TEMPERATURE_DOT_Y) > 20);

  pressure();

  printf(fails ? "%d FAIL\n" : "test_steam_dot: ALL OK\n", fails);
  CHECK(unfinishedWindows() == 0);
  return fails != 0;
}
