// CrashTrial.cpp: see CrashTrial.h. Empty without the flag of the trial build.

#ifdef CRASH_TRIAL
#include "../../../common/config/Config.h"
#include "../ConsoleOut.h"
#include "../CrashTrial.h"
#include <soc/gpio_reg.h>

static const uint32_t REMIND_MS = 10000;

static bool isOn(uint8_t pin) {
  return REG_READ(GPIO_OUT_REG) >> pin & 1;   // what the program asks of the pin, as ssrOff() clears it
}

static void run(CrashTrialLine::Word word) {
  if (word == CrashTrialLine::UNKNOWN) {
    consolePrintln("ERR trial: x crash, or x block");
    return;
  }
  const bool pump = isOn(PIN_PUMP_RELAY), heater = isOn(PIN_HEATER_RELAY), valve = isOn(PIN_VALVE_RELAY);
  char line[96];
  snprintf(line, sizeof(line), "%s: pump %d, heater %d, valve %d%s", word == CrashTrialLine::CRASH ? "TRIAL crash" : "TRIAL block", pump, heater, valve,
           pump && heater && valve ? "" : " | ERR not done, all three must be on: s boiler 1, then g flush");
  consolePrintln(line);
  if (!pump || !heater || !valve) {
    return;
  }
  consoleFlush();
  delay(50);   // the line leaves by the USB before everything stops
  if (word == CrashTrialLine::CRASH) {
    abort();
  }
  for (volatile uint32_t turns = 0;; turns = turns + 1) {
  }
}

int crashTrialRead(bool lineStart) {
  static CrashTrialLine line;
  static uint32_t remindedAt = 0;
  if (lineStart && (remindedAt == 0 || millis() - remindedAt >= REMIND_MS)) {
    remindedAt = millis() | 1;
    consolePrintln("CRASH-TEST BUILD, not for the machine: x crash, x block. Bench and LEDs only");
  }
  if (Serial.available() <= 0) {
    return -1;
  }
  const int character = Serial.read();
  CrashTrialLine::Word word;
  if (!line.take(character, lineStart, millis(), word)) {
    return character;
  }
  if (word != CrashTrialLine::NOTHING) {
    run(word);
  }
  return -1;
}
#endif
