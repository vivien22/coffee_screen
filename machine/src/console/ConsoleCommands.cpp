// ConsoleCommands.cpp: the answers to the commands of the serial console that the machine gives (see ConsoleCommands.h).

#include "ConsoleCommands.h"
#include "../common/config/Config.h"
#include "RemoteSettings.h"
#include "../core/storage/BootLog.h"
#include "../core/storage/Flash.h"
#include "../hw/drivers/CJMCU111.h"
#include "../hw/platform/FormatFixed.h"
#include "../hw/platform/ConsoleOut.h"
#include <stdlib.h>
#include <string.h>

// The command b
void ConsoleCommands::answerPressure() {
  if (!m_.console.pressureAsked()) {
    return;
  }
  consoleStart(m_.control.flashQuiet());
  char line[260];
  m_.control.pressureStatus(line, sizeof(line));
  consolePrintln((const char *)line);
}

// The commands p, e, h, d and l, in this order
void ConsoleCommands::answerRequests(uint32_t now) {
  if (m_.console.perfAsked()) {
    consoleStart(m_.control.flashQuiet());
    char probe[160];
    m_.control.probeDiagnosis(probe, sizeof(probe));   // after the line of the performance trace: the probe, then the restarts
    consolePrintln((const char *)probe);
    for (uint8_t i = 0; m_.control.probeOutOfRangeLine(i, probe, sizeof(probe)); i++) {
      consolePrintln((const char *)probe);
    }
    bootLogPrint();
  }
  if (m_.console.encoderAsked()) {
    consoleStart(m_.control.flashQuiet());
    char line[100];
    CJMCU111::takeStatusLine(line, sizeof(line));   // the command e of the serial console: the counters start again
    consolePrintln((const char *)line);
  }
  if (m_.console.heatAsked()) {
    consoleStart(m_.control.flashQuiet());
    const int boiler = m_.settings.boiler ? 1 : 0;
    char line[32];
    if (m_.snapshot.temperatureValid) {
      snprintf(line, sizeof(line), "HEAT %d %d", (int)(m_.snapshot.celsius + 0.5f), boiler);   // (celsius: the probe minus the offset)
    } else {
      snprintf(line, sizeof(line), "HEAT - %d", boiler);
    }
    consolePrintln((const char *)line);
  }
  if (m_.console.dimmerAsked()) {
    consoleStart(m_.control.flashQuiet());
    char line[240];
    m_.control.dimmerStatus(now, line, sizeof(line));   // the command d of the serial console
    consolePrintln((const char *)line);
  }
  if (m_.console.waterAsked()) {
    consoleStart(m_.control.flashQuiet());
    char line[140] = "WATER ";
    const size_t used = strlen(line);
    m_.control.waterStatus(line + used, (uint16_t)(sizeof(line) - used));   // the command l: for the two distances of the settings
    consolePrintln((const char *)line);
  }
}

// The command s of the serial console (console/RemoteSettings.h). The list can always be read. A change is refused while
// something runs (extraction, flush, warm up, steaming, cooldown): it is applied and WRITTEN at once, so that "OK" means saved
// (the phone may be unplugged right after, and it is the only power of the board when the machine is off).
void ConsoleCommands::handleSettingsLine(const char *line) {
  char text[32];
  strncpy(text, line, sizeof(text) - 1);
  text[sizeof(text) - 1] = '\0';
  const char *name = strtok(text, " ");

  // "@<slot>": the profile the line is about; without it, the one chosen on the machine
  uint8_t chosen = (uint8_t)m_.settings.profile;
  uint8_t profile = chosen;
  bool explicitProfile = false;
  if (name && name[0] == '@') {
    explicitProfile = true;
    profile = profileIndexOfSlot((uint8_t)atoi(name + 1));
    if (line[0] != ' ' || name[1] < '0' || name[1] > '0' + PROFILE_SLOTS - 1 || name[2] || profileAt(profile).slot != (uint8_t)(name[1] - '0')) {
      consolePrintln("ERR unknown profile");
      return;
    }
    name = strtok(0, " ");
  }
  Settings view = m_.settings;   // the settings in force as seen with that profile chosen (what is being set on the machine is not in them)
  view.switchProfile(profile);

  if (!name) {
    // The stop delays the machine learned come with the list and can be changed: the flow meters (one per profile) and the scale.
    // Read where the control publishes them (model/LearnedValues.h): nothing is asked of it for a list.
    const LearnedValues::OfProfile &learned = m_.learned.of(profile);
    const float dropDelay = learned.dropDelay, dropVolume = learned.dropVolume;
    const LearnedDelay delays[] = {
      {"flowstop", learned.flowStop},
      {"scalestop", m_.learned.scaleStop},
      {"barloss", learned.barLoss},
      {"dropdelay", dropDelay < 0.0f ? 0.0f : dropDelay},   // the two of the first drop stay last: left out when not used
      {"dropvolume", dropVolume < 0.0f ? 0.0f : dropVolume},
    };
    const uint8_t count = sizeof(delays) / sizeof(delays[0]) - (usesFirstDrop(view, profile) ? 0 : 2);
    printRemoteSettings(view, delays, count, profileAt(chosen).slot, m_.snapshot.waterSensor);
    return;
  }
  const char *value = strtok(0, " ");
  if ((line[0] != ' ') || !value || strtok(0, " ")) {
    consolePrintln("ERR syntax: s <name> <value>");
    return;
  }
  if (busy()) {
    consolePrintln("ERR busy");
    return;
  }

  if (isDelaySetting(name)) {
    // A stop delay is not in Settings: it is given to the extraction and written to its own place (one block operation)
    float seconds = 0.0f;
    switch (setDelaySetting(name, value, seconds)) {
      case REMOTE_BAD_VALUE:     consolePrintln("ERR bad value");     return;
      case REMOTE_OUT_OF_RANGE:  consolePrintln("ERR out of range");  return;
      default:                   break;
    }
    const uint16_t failures = flashFailures();
    m_.control.setLearnedValue(name, profile, seconds);
    if (flashFailures() != failures) {
      consolePrintln("ERR not saved");   // applied, but a block of the data flash could not be written: to be sent again
      return;
    }
    printRemoteDelay(name, seconds);
    return;
  }

  // The line is checked first, on the settings as they are: a refused line changes nothing
  switch (setRemoteSetting(view, name, value)) {
    case REMOTE_UNKNOWN_NAME:  consolePrintln("ERR unknown name");  return;
    case REMOTE_BAD_VALUE:     consolePrintln("ERR bad value");     return;
    case REMOTE_OUT_OF_RANGE:  consolePrintln("ERR out of range");  return;
    default:                   break;
  }

  // What the user was setting on the machine is validated first (nothing of it is lost), then the value is built from the settings in
  // force. The profile of a line without "@" is the one of the machine, which that validation may have changed.
  view = m_.host.settingsForChange();
  chosen = (uint8_t)view.profile;
  if (!explicitProfile) {
    profile = chosen;
  }
  view.switchProfile(profile);
  setRemoteSetting(view, name, value);
  const Settings edited = view;
  view.switchProfile(chosen);   // back to the profile of the machine, with the change kept under the one edited
  const uint16_t failures = flashFailures();
  m_.host.applyRemoteSettings(view, strcmp(name, "boiler") == 0);
  if (flashFailures() != failures) {
    consolePrintln("ERR not saved");   // applied, but a block of the data flash could not be written: to be sent again
    return;
  }
  printRemoteSetting(edited, name);
}

// ------------------------------------------------------------
// The calibration of the pressure (console line "c <step>", pump/PressureCalibration.h, asked by the user 2026-12-06). Only at rest:
// nothing running, no steaming, no error, the transducer read and trusted. The answers are lines "CAL ..." (or "ERR ...").

void ConsoleCommands::handleCalibrationLine(const char *line, uint32_t now) {
  char text[24];
  strncpy(text, line, sizeof(text) - 1);
  text[sizeof(text) - 1] = '\0';
  const char *name = strtok(text, " ");
  const char *value = name ? strtok(0, " ") : 0;
  const char *option = value ? strtok(0, " ") : 0;
  const char *extra = option ? strtok(0, " ") : 0;
  if (value && (strcmp(value, "scale") == 0 || strcmp(value, "open") == 0 || strcmp(value, "save") == 0)) {
    extra = option;   // "c flow scale", "c opv save": the option without a number
    option = value;
    value = 0;
  }
  if (!name) {
    consolePrintln("CAL steps: c zero | c opv [count] [save] | c filter [level] | c flow [level] [scale|open] | c stop");
    consolePrintln("CAL c opv [count]: that many measurements in a row (10 at most), then the mean, the min and the max");
    consolePrintln("CAL c opv [count] save: the mean is also stored in the EEPROM if every measurement is complete (shown by b)");
    consolePrintln("CAL c flow: valve closed, In against Out; scale = OPV return into a container on the scale, weighed too");
    consolePrintln("CAL c flow open: valve OPEN, no portafilter, container on the scale under the grouphead, In against the weight");
    return;
  }
  if (strcmp(name, "stop") == 0) {
    if (!m_.control.stopCalibration("asked")) {
      consolePrintln("CAL nothing to stop");
    }
    return;
  }
  if (!m_.snapshot.pressurePresent) {
    consolePrintln("ERR no pressure transducer (PRESSURE_SENSOR is off)");
    return;
  }
  if (!m_.snapshot.pressureValid) {
    consolePrintln("ERR the pressure cannot be trusted (transducer fault)");
    return;
  }
  if (m_.snapshot.calibrating || busy() || m_.snapshot.state == EXTRACTION_ERROR_NO_WATER || m_.snapshot.standby) {
    consolePrintln("ERR busy");
    return;
  }

  if (strcmp(name, "zero") == 0) {
    calibratePressureZero();
    return;
  }
  PressureCalibrationStep step = PRESSURE_CAL_NONE;
  if (strcmp(name, "opv") == 0) step = PRESSURE_CAL_OPV;
  else if (strcmp(name, "filter") == 0) step = PRESSURE_CAL_FILTER;
  else if (strcmp(name, "flow") == 0) step = PRESSURE_CAL_FLOW;
  if (step == PRESSURE_CAL_NONE) {
    consolePrintln("ERR unknown step");
    return;
  }
  const int number = value ? atoi(value) : 0;   // a pump level, but for "opv": how many measurements
  const int lowest = step == PRESSURE_CAL_OPV ? 1 : PUMP_START_LEVEL;
  const int highest = step == PRESSURE_CAL_OPV ? PRESSURE_CAL_OPV_COUNT_MAX : PUMP_LEVEL_FULL;
  if (value && (number < lowest || number > highest)) {
    char error[32];
    snprintf(error, sizeof(error), step == PRESSURE_CAL_OPV ? "ERR bad count (%d to %d)" : "ERR bad level", lowest, highest);
    consolePrintln((const char *)error);
    return;
  }
  if (step == PRESSURE_CAL_OPV && option) {   // "save", and nothing after it ("c opv save 5" must not store a single measurement)
    if (extra || strcmp(option, "save") != 0) {
      consolePrintln("ERR unknown option");
      return;
    }
    step = PRESSURE_CAL_OPV_SAVE;
  } else if (option) {   // "scale" or "open", and only for the flow: both are weighed
    const bool open = strcmp(option, "open") == 0;
    if (step != PRESSURE_CAL_FLOW || (!open && strcmp(option, "scale") != 0)) {
      consolePrintln("ERR unknown option");
      return;
    }
    if (!m_.snapshot.scaleReady) {
      consolePrintln("ERR no weight from the scale");
      return;
    }
    step = open ? PRESSURE_CAL_FLOW_OPEN : PRESSURE_CAL_FLOW_SCALE;
  }
  // The control checks again with its real state (a command of this very pass may have started something): the same answer as above
  if (!m_.control.startCalibration(step, now, (uint8_t)number)) {
    consolePrintln("ERR busy");
  }
}

// Console line o: "o 1" opens the valve, "o 0" closes it. Refused when anything runs (the pump or the valve belong to it): the control
// decides, with its real state.
void ConsoleCommands::handleValveLine(const char *line) {
  while (*line == ' ') {
    line++;
  }
  const bool open = (*line == '1' || *line == 'o' || *line == 'O');
  const bool close = (*line == '0' || *line == 'c' || *line == 'C');
  if (!open && !close) {
    consolePrintln("VALVE ? (o 1 opens, o 0 closes)");
    return;
  }
  if (!m_.control.openValve(open)) {
    consolePrintln("VALVE refused (busy)");
    return;
  }
  consolePrintln(open ? "VALVE open" : "VALVE closed");
}

// The transducer reads 0 bar now (the user knows it: the machine at rest, the pressure let out by a flush): the ratio of its filtered
// pressure becomes the zero, kept in the EEPROM. Refused out of 0.4..0.6 V (a pressure left in the circuit, or another transducer).
void ConsoleCommands::calibratePressureZero() {
  const float before = m_.control.pressureZero();
  const float ratio = before + m_.control.pressureBar() * (PRESSURE_SPAN_RATIO / PRESSURE_FULL_SCALE_BAR);
  char line[96], was[12], now[12], bar[12];
  formatFixed(bar, sizeof(bar), m_.control.pressureBar(), 2);
  if (!(ratio >= PRESSURE_ZERO_MIN_RATIO && ratio <= PRESSURE_ZERO_MAX_RATIO)) {
    snprintf(line, sizeof(line), "ERR zero refused: it reads %s bar, out of 0.4..0.6 V (pressure left in the circuit?)", bar);
    consolePrintln((const char *)line);
    return;
  }
  m_.control.setPressureZero(ratio);
  formatFixed(was, sizeof(was), before * 100.0f, 2);   // in % of the 5 V
  formatFixed(now, sizeof(now), ratio * 100.0f, 2);
  snprintf(line, sizeof(line), "CAL ZERO %s %% of 5 V (was %s %%, it read %s bar)", now, was, bar);
  consolePrintln((const char *)line);
}
