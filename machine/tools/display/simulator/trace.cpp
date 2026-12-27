// trace.cpp: see trace.h

#include "trace.h"
#include <deque>
#include <sstream>
#include "Arduino.h"
#include "pass_cost.h"
#include "src/common/config/Config.h"

// Hours of the heater that goes on and off; a page that never asks for the lines must not fill the memory
static const size_t LINES_MAX = 100000;

static std::deque<std::string> lines;

static bool isOn(uint8_t pin) { return stubPins[pin] == HIGH; }

// What makes a new line when it changes. The outputs are the levels of the pins, not what the firmware says of them.
static std::string switches(const MachineSnapshot &s) {
  std::ostringstream json;
  json << "\"pump\":" << isOn(PIN_PUMP_RELAY) << ",\"valve\":" << isOn(PIN_VALVE_RELAY) << ",\"heater\":" << isOn(PIN_HEATER_RELAY)
       << ",\"state\":" << (int)s.state << ",\"active\":" << s.active << ",\"noWater\":" << s.noWaterError << ",\"settling\":" << s.settlePending
       << ",\"weighed\":" << s.weighed << ",\"calOffered\":" << s.calOffered << ",\"calibrating\":" << s.calibrating
       << ",\"steaming\":" << s.steaming << ",\"cooldown\":" << s.cooldown << ",\"standby\":" << s.standby << ",\"screenOff\":" << s.screenOff
       << ",\"past\":" << (s.pastCoffee.open && s.pastCoffee.ready) << ",\"graph\":" << (s.pressureCurve.makesLine() && s.temperatureValid) << ",\"probeOk\":" << s.temperatureValid
       << ",\"tank\":" << (int)s.waterPercent << ",\"scaleReady\":" << s.scaleReady;
  return json.str();
}

// What moves all the time: given with a line, never the reason of one
static std::string values(const MachineSnapshot &s) {
  std::ostringstream json;
  json << "\"ms\":" << s.at << ",\"level\":" << (int)stubDimmer.regs[0x10] << ",\"bar\":" << s.bar << ",\"celsius\":" << s.celsius
       << ",\"volume\":" << s.volumeTenths / 10.0 << ",\"grams\":" << s.scaleGrams << ",\"seconds\":" << s.durationSeconds
       << ",\"loss\":" << s.settingsLossMl << ",\"samples\":" << s.pressureCurve.count;
  return json.str();
}

std::string traceNow(const MachineSnapshot &snapshot) { return "{" + values(snapshot) + "," + switches(snapshot) + "}"; }

std::string traceStop(const MachineSnapshot &snapshot) {
  return "{" + values(snapshot) + "," + switches(snapshot) + ",\"clock\":" + std::to_string(stubNow) + ",\"halfDrawn\":" + (passHalfDrawn() ? "true" : "false") + "}";
}

void traceFollow(const MachineSnapshot &snapshot) {
  static std::string before;
  const std::string now = switches(snapshot);
  if (now != before) {
    before = now;
    lines.push_back(traceNow(snapshot));
    if (lines.size() > LINES_MAX) {
      lines.pop_front();
    }
  }
}

std::string traceTake() {
  std::string json = "[";
  for (const std::string &line : lines) {
    json += (json.size() > 1 ? "," : "") + line;
  }
  lines.clear();
  return json + "]";
}
