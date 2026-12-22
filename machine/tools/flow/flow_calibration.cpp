// flow_calibration (flash the machine again afterwards: pio run -t upload): the sensor on A2 against the In sensor on A1, the two
// wired IN SERIES so that they count the same water. In is the reference (FLOW_K_FACTOR_IN).
// The heater (D5) and the valve (A3) are always off. The pump (SSR D4, dimmer at 100 %) runs ONLY after a start:
//   start button (A0 to GND) or the letter g : the NEXT STEP only. Step 0 = priming (not weighed), steps 1 to 5 = 50 ml,
//     steps 6 to 10 = 140 ml (counted by In). The water of each step is weighed by the user.
//   start button or the letter x while the pump runs : stop, the step is not counted and the next push does it again
//   the letter u : forget the last step (spilled...), it is done again     the letter r : back to step 0
//   the letter p : the results (they are in RAM only: lost at a reset or without power; the data flash holds the journal),
//     with the pulses counted AFTER the end of the last step (drips, a siphon)
// A step: pump on until In has counted its volume, pump off, the pulses still counted for 2 s.
// Safety: the run is abandoned if the dimmer is silent or not ready, if one of the sensors counts (almost) nothing after 5 s, or if
// a step lasts 60 s. Watchdog: 5.6 s (the period the R4 can do, WATCHDOG_MS) without a refresh = restart, the SSR opens (pins released).
#include <Arduino.h>
#include <WDT.h>
#include "../../src/common/config/Config.h"
#include "../../src/hw/drivers/PumpDimmer.h"

static const uint8_t STEPS = 10;           // the weighed steps, after the priming
static const float PRIMING_ML = 50.0f;
static float stepMl(uint8_t step) { return step == 0 ? PRIMING_ML : step <= 5 ? 50.0f : 140.0f; }
static const uint32_t SETTLE_MS = 2000;       // water still moving after the stop
static const uint32_t MAX_RUN_MS = 60000;
static const uint32_t NO_WATER_MS = 5000;
static const uint32_t NO_WATER_PULSES = 20;   // fewer than this on a sensor after NO_WATER_MS: no water, or not wired

static PumpDimmer dimmer;
static volatile uint32_t pulsesIn = 0;
static volatile uint32_t pulsesOut = 0;

static void countIn() { pulsesIn++; }
static void countOut() { pulsesOut++; }

struct Result {
  uint32_t in;
  uint32_t out;
  uint32_t runMs;
};
static Result results[STEPS];

enum State { IDLE, RUNNING, SETTLING };
static State state = IDLE;
static uint8_t step = 0;   // the next step to do (0 = the priming), STEPS + 1 = all done
static uint32_t since = 0;
static uint32_t runMs = 0;
static Result last = {0, 0, 0};   // the pulses at the end of the last step: what comes afterwards is shown by p

static void readPulses(uint32_t &in, uint32_t &out) {
  noInterrupts();
  in = pulsesIn;
  out = pulsesOut;
  interrupts();
}

static void pump(bool on) { digitalWrite(PIN_PUMP_RELAY, on ? HIGH : LOW); }

static void printLine(uint8_t number, const Result &r) {
  const float ml = r.in / FLOW_K_FACTOR_IN;
  Serial.print("STEP ");
  Serial.print((int)number);
  Serial.print(" in ");
  Serial.print((unsigned long)r.in);
  Serial.print(" out ");
  Serial.print((unsigned long)r.out);
  Serial.print(" ms ");
  Serial.print((unsigned long)r.runMs);
  Serial.print(" ml ");
  Serial.print(ml, 2);
  Serial.print(" flow ");
  Serial.print(r.runMs ? ml * 1000.0f / r.runMs : 0.0f, 2);
  Serial.print(" K ");
  Serial.println(ml > 0 ? r.out / ml : 0.0f, 3);
}

static void printResults() {
  Serial.println("RESULTS");
  for (uint8_t number = 1; number < step && number <= STEPS; number++) {
    printLine(number, results[number - 1]);
  }
  uint32_t in;
  uint32_t out;
  readPulses(in, out);
  if (state == IDLE && last.in > 0) {
    Serial.print("AFTER the last step: in ");
    Serial.print((unsigned long)(in - last.in));
    Serial.print(" out ");
    Serial.println((unsigned long)(out - last.out));
  }
  Serial.print("NEXT step ");
  Serial.println((int)step);
  Serial.println("END");
}

static void abandon(const char *why) {
  pump(false);
  state = IDLE;
  uint32_t in;
  uint32_t out;
  readPulses(in, out);
  Serial.print("STOPPED: ");
  Serial.print(why);
  Serial.print(" (pulses in ");
  Serial.print((unsigned long)in);
  Serial.print(" out ");
  Serial.print((unsigned long)out);
  Serial.println(")");
}

static void startRun(uint32_t now) {
  if (step > STEPS) {
    Serial.println("ALL DONE (p: results, r: start again)");
    return;
  }
  if (!dimmer.ready(now) || dimmer.level() != 100) {
    Serial.println("NOT STARTED: the dimmer is not ready (mains on?)");
    { char line[240]; dimmer.takeStatus(now, line, sizeof(line)); Serial.println(line); }
    return;
  }
  last.in = 0;
  noInterrupts();
  pulsesIn = 0;
  pulsesOut = 0;
  interrupts();
  state = RUNNING;
  since = now;
  pump(true);
  Serial.print("RUN step ");
  Serial.print((int)step);
  Serial.print(", ");
  Serial.print(stepMl(step), 0);
  Serial.println(" ml");
}

// The button, once per push (the level has to stay PUSH_BUTTON_DEBOUNCE_MS)
static bool buttonPushed(uint32_t now) {
  static bool down = false;
  static bool raw = false;
  static uint32_t changedAt = 0;
  const bool level = digitalRead(PIN_START_BUTTON) == LOW;
  if (level != raw) {
    raw = level;
    changedAt = now;
  }
  if (raw != down && now - changedAt >= PUSH_BUTTON_DEBOUNCE_MS) {
    down = raw;
    return down;
  }
  return false;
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
  dimmer.begin();
  dimmer.setLevel(100);
  WDT.begin(WATCHDOG_MS);
}

void loop() {
  WDT.refresh();
  const uint32_t now = millis();
  dimmer.update(now);

  const bool pushed = buttonPushed(now);
  const int letter = Serial.available() ? Serial.read() : -1;

  if (state == RUNNING && (pushed || letter == 'x')) {
    abandon("asked");
    return;
  }
  if (state == IDLE) {
    if (pushed || letter == 'g') {
      startRun(now);
      return;
    }
    if (letter == 'u' && step > 0) {
      step--;
      last.in = 0;
      Serial.print("NEXT step ");
      Serial.println((int)step);
    } else if (letter == 'r') {
      step = 0;
      last.in = 0;
      Serial.println("NEXT step 0");
    }
  }
  if (letter == 'p') {
    printResults();
    { char line[240]; dimmer.takeStatus(now, line, sizeof(line)); Serial.println(line); }
  }

  uint32_t in;
  uint32_t out;
  readPulses(in, out);

  switch (state) {
    case RUNNING:
      if (dimmer.silent()) {
        abandon("dimmer silent");
      } else if (now - since >= NO_WATER_MS && (in < NO_WATER_PULSES || out < NO_WATER_PULSES)) {
        abandon("a sensor does not count");
      } else if (now - since >= MAX_RUN_MS) {
        abandon("too long");
      } else if (in >= (uint32_t)(stepMl(step) * FLOW_K_FACTOR_IN + 0.5f)) {
        pump(false);
        runMs = now - since;
        since = now;
        state = SETTLING;
      }
      break;
    case SETTLING:
      if (now - since >= SETTLE_MS) {
        const Result r = {in, out, runMs};
        if (step > 0) {
          results[step - 1] = r;
        }
        last = r;
        printLine(step, r);
        step++;
        state = IDLE;
        Serial.print("NEXT step ");
        Serial.println((int)step);
      }
      break;
    default:
      break;
  }
}
