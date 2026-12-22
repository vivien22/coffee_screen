// pump_level (flash the machine again afterwards: pio run -t upload): which flow does the pump give at each level of the dimmer?
// Asked by the user 2026-12-08, to measure the lowest level the pump works at. Nothing must oppose the pump: no portafilter, a
// container of 500 ml at least under the grouphead. The valve (A3) is OPEN whenever the pump runs, the heater (D5) is always off.
//
// By hand: the encoder sets the level, 0 % at the start, 1 % per notch. The screen shows the level and the flow In (and Out, the water
// of the OPV: it should stay at 0). The start button stops the pump (0 %). Without a notch for 60 s the pump stops by itself.
// Automatic (serial 115200): the letter s runs the sweep (3 s of priming at 100 %, then each level of LEVELS for SETTLE_MS +
// MEASURE_MS, one line SWEEP per level), x or the start button stops it. l<number> + enter sets a level as the encoder does.
//
// Safety: the pump stops if the dimmer is silent or not ready. Watchdog: 5.6 s (the period the R4 can do, WATCHDOG_MS) without a refresh = restart (the relays open).
#include <Arduino.h>
#include <WDT.h>
#include <Adafruit_GC9A01A.h>
#include "../../src/common/config/Config.h"
#include "../../src/hw/drivers/CJMCU111.h"
#include "../../src/hw/drivers/PumpDimmer.h"

static const uint8_t LEVELS[] = {10, 12, 14, 16, 18, 20, 22, 24, 26, 28, 30, 32, 34, 36, 38, 40, 42, 44, 46, 48, 50, 60, 70, 80, 100};
static const uint8_t LEVEL_COUNT = sizeof(LEVELS);
static const uint32_t PRIME_MS = 3000;
static const uint32_t SETTLE_MS = 2000;
static const uint32_t MEASURE_MS = 3000;
static const uint32_t IDLE_STOP_MS = 60000;
static const uint32_t SCREEN_MS = 500;

static Adafruit_GC9A01A tft(PIN_TFT_CS, PIN_TFT_DC, PIN_TFT_RST);
static CJMCU111 encoder(PIN_ENCODER_GA, PIN_ENCODER_GB, LONG_PUSH_MS, DOUBLE_PUSH_MS);
static PumpDimmer dimmer;

static volatile uint32_t pulsesIn = 0;
static volatile uint32_t pulsesOut = 0;
static void countIn() { pulsesIn++; }
static void countOut() { pulsesOut++; }

static uint8_t level = 0;
static uint32_t actionAt = 0;      // the last notch (the pump stops IDLE_STOP_MS after it)

// The sweep: -1 = not running, 0 = the priming, 1..LEVEL_COUNT = LEVELS[sweep - 1]
static int sweep = -1;
static uint32_t phaseAt = 0;
static bool measuring = false;
static uint32_t inAtMeasure = 0;
static uint32_t outAtMeasure = 0;

static void readPulses(uint32_t &in, uint32_t &out) {
  noInterrupts();
  in = pulsesIn;
  out = pulsesOut;
  interrupts();
}

// The pump at a level: the dimmer, the SSR (off at 0) and the valve (open while the pump runs, so that nothing opposes it)
static void setPump(uint8_t percent) {
  level = percent > 100 ? 100 : percent;
  dimmer.setLevel(level);
  if (level > 0) {
    digitalWrite(PIN_VALVE_RELAY, HIGH);
    digitalWrite(PIN_PUMP_RELAY, HIGH);
  } else {
    digitalWrite(PIN_PUMP_RELAY, LOW);
    digitalWrite(PIN_VALVE_RELAY, LOW);
  }
}

static void stopAll(const char *why) {
  sweep = -1;
  setPump(0);
  Serial.print("STOPPED: ");
  Serial.println(why);
}

static void enterSweepStep(int step, uint32_t now) {
  sweep = step;
  phaseAt = now;
  measuring = false;
  setPump(step == 0 ? 100 : LEVELS[step - 1]);
}

static void updateSweep(uint32_t now) {
  const uint32_t elapsed = now - phaseAt;
  if (sweep == 0) {
    if (elapsed >= PRIME_MS) {
      enterSweepStep(1, now);
    }
    return;
  }
  if (!measuring && elapsed >= SETTLE_MS) {
    measuring = true;
    readPulses(inAtMeasure, outAtMeasure);
  }
  if (measuring && elapsed >= SETTLE_MS + MEASURE_MS) {
    uint32_t in;
    uint32_t out;
    readPulses(in, out);
    const float seconds = (elapsed - SETTLE_MS) / 1000.0f;
    Serial.print("SWEEP level ");
    Serial.print((int)level);
    Serial.print(" dimmer ");
    Serial.print((int)dimmer.level());
    Serial.print(" in_pulses ");
    Serial.print((unsigned long)(in - inAtMeasure));
    Serial.print(" in_ml_s ");
    Serial.print((in - inAtMeasure) / FLOW_K_FACTOR_IN / seconds, 2);
    Serial.print(" out_pulses ");
    Serial.println((unsigned long)(out - outAtMeasure));
    if (sweep >= LEVEL_COUNT) {
      stopAll("sweep done");
    } else {
      enterSweepStep(sweep + 1, now);
    }
  }
}

// One line of the screen, over its own background (no flicker): the text is padded by the caller
static void line(int16_t y, uint8_t size, uint16_t color, const char *text) {
  tft.setTextSize(size);
  tft.setTextColor(color, GC9A01A_BLACK);
  tft.setCursor(120 - (int16_t)strlen(text) * 3 * size, y);
  tft.print(text);
}

// Every SCREEN_MS: the level and the flows over the last 2 s
static void updateScreen(uint32_t now) {
  static uint32_t drawnAt = 0;
  static uint32_t in[4];
  static uint32_t out[4];
  if (now - drawnAt < SCREEN_MS) {
    return;
  }
  drawnAt = now;
  uint32_t inNow;
  uint32_t outNow;
  readPulses(inNow, outNow);
  const float inFlow = (inNow - in[0]) / FLOW_K_FACTOR_IN / (4 * SCREEN_MS / 1000.0f);
  const float outFlow = (outNow - out[0]) / FLOW_K_FACTOR_OUT / (4 * SCREEN_MS / 1000.0f);
  for (uint8_t i = 0; i < 3; i++) {
    in[i] = in[i + 1];
    out[i] = out[i + 1];
  }
  in[3] = inNow;
  out[3] = outNow;

  char text[20];
  snprintf(text, sizeof(text), "%3d%%", level);
  line(60, 6, GC9A01A_WHITE, text);
  snprintf(text, sizeof(text), "IN %2d.%02d", (int)inFlow, (int)(inFlow * 100) % 100);
  line(130, 3, GC9A01A_CYAN, text);
  snprintf(text, sizeof(text), "OUT %2d.%02d", (int)outFlow, (int)(outFlow * 100) % 100);
  line(165, 2, GC9A01A_ORANGE, text);
  line(192, 2, GC9A01A_RED, !dimmer.ready(now) ? "NO DIMMER" : sweep >= 0 ? "  SWEEP  " : "         ");
}

static void startSweep(uint32_t now) {
  if (!dimmer.ready(now)) {
    Serial.println("NOT STARTED: the dimmer is not ready (mains on?)");
    { char line[240]; dimmer.takeStatus(now, line, sizeof(line)); Serial.println(line); }
    return;
  }
  Serial.println("SWEEP start");
  enterSweepStep(0, now);
}

static void readSerial(uint32_t now) {
  static char buffer[8];
  static uint8_t length = 0;
  while (Serial.available()) {
    const char c = (char)Serial.read();
    if (c == '\n' || c == '\r') {
      buffer[length] = 0;
      length = 0;
      if (buffer[0] == 's') {
        startSweep(now);
      } else if (buffer[0] == 'x') {
        stopAll("asked");
      } else if (buffer[0] == 'l') {
        sweep = -1;
        actionAt = now;
        setPump((uint8_t)constrain(atoi(buffer + 1), 0, 100));
      } else if (buffer[0] == 'd') {
        { char line[240]; dimmer.takeStatus(now, line, sizeof(line)); Serial.println(line); }
      }
    } else if (length < sizeof(buffer) - 1) {
      buffer[length++] = c;
    }
  }
}

void setup() {
  const uint8_t outputs[] = {PIN_PUMP_RELAY, PIN_HEATER_RELAY, PIN_VALVE_RELAY};
  for (uint8_t pin : outputs) {
    digitalWrite(pin, LOW);
    pinMode(pin, OUTPUT);
    digitalWrite(pin, LOW);
  }
  pinMode(PIN_START_BUTTON, INPUT_PULLUP);
  pinMode(PIN_FLOW_IN, INPUT_PULLUP);    // before attachInterrupt() on this core
  pinMode(PIN_FLOW_OUT, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(PIN_FLOW_IN), countIn, FALLING);
  attachInterrupt(digitalPinToInterrupt(PIN_FLOW_OUT), countOut, FALLING);
  Serial.begin(115200);
  tft.begin();
  tft.fillScreen(GC9A01A_BLACK);
  analogWrite(PIN_TFT_BL, 255);
  line(30, 2, GC9A01A_ORANGE, "PUMP LEVEL");
  encoder.begin();
  dimmer.begin();
  dimmer.setLevel(0);
  WDT.begin(WATCHDOG_MS);
}

void loop() {
  WDT.refresh();
  const uint32_t now = millis();
  dimmer.update(now);
  readSerial(now);

  byte left = 0;
  byte right = 0;
  PushEvent push = PUSH_NONE;
  if (encoder.update(left, right, push) && left != right) {
    sweep = -1;
    actionAt = now;
    setPump((uint8_t)constrain((int)level + right - left, 0, 100));
  }
  if (digitalRead(PIN_START_BUTTON) == LOW && (level > 0 || sweep >= 0)) {
    stopAll("start button");
  }
  if (level > 0 && (dimmer.silent() || !dimmer.ready(now))) {
    stopAll("dimmer silent or not ready");
  }
  if (sweep >= 0) {
    updateSweep(now);
  } else if (level > 0 && now - actionAt >= IDLE_STOP_MS) {
    stopAll("60 s without action");
  }
  updateScreen(now);
}
