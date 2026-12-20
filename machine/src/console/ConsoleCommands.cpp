// ConsoleCommands.cpp: the answers to the commands of the serial console that the machine gives (see ConsoleCommands.h).

#include "ConsoleCommands.h"
#include "../Config.h"
#include "../settings/RemoteSettings.h"
#include "../settings/BootLog.h"
#include "../drivers/CJMCU111.h"
#include "../platform/ConsoleOut.h"
#include <stdlib.h>
#include <string.h>

// The command b
void ConsoleCommands::answerPressure() {
  if (!m_.console.pressureAsked()) {
    return;
  }
  consoleStart(m_.host.flashQuiet());
  char line[200];
  m_.pressure.takeStatus(line, sizeof(line));
  consolePrintln((const char *)line);
}

// The commands p, e, h and d, in this order
void ConsoleCommands::answerRequests(uint32_t now) {
  if (m_.console.perfAsked()) {
    consoleStart(m_.host.flashQuiet());
    char probe[160];
    m_.temperature.takeDiagnosis(probe, sizeof(probe));   // after the line of the performance trace: the probe, then the restarts
    consolePrintln((const char *)probe);
    for (uint8_t i = 0; m_.temperature.outOfRangeLine(i, probe, sizeof(probe)); i++) {
      consolePrintln((const char *)probe);
    }
    bootLogPrint();
  }
  if (m_.console.encoderAsked()) {
    consoleStart(m_.host.flashQuiet());
    char line[100];
    CJMCU111::takeStatusLine(line, sizeof(line));   // the command e of the serial console: the counters start again
    consolePrintln((const char *)line);
  }
  if (m_.console.heatAsked()) {
    consoleStart(m_.host.flashQuiet());
    const int boiler = m_.editor.settings().boiler ? 1 : 0;
    char line[32];
    if (m_.temperature.isValid()) {
      snprintf(line, sizeof(line), "HEAT %d %d", (int)(m_.temperature.celsius() - m_.editor.settings().tempOffset + 0.5f), boiler);
    } else {
      snprintf(line, sizeof(line), "HEAT - %d", boiler);
    }
    consolePrintln((const char *)line);
  }
  if (m_.console.dimmerAsked()) {
    consoleStart(m_.host.flashQuiet());
    char line[240];
    m_.dimmer.takeStatus(now, line, sizeof(line));   // the command d of the serial console
    consolePrintln((const char *)line);
  }
}

// The command s of the serial console (settings/RemoteSettings.h). The list can always be read. A change is refused while
// something runs (extraction, flush, warm up, steaming, cooldown): it is applied and WRITTEN at once, so that "OK" means saved
// (the phone may be unplugged right after, and it is the only power of the board when the machine is off).
void ConsoleCommands::handleSettingsLine(const char *line) {
  char text[32];
  strncpy(text, line, sizeof(text) - 1);
  text[sizeof(text) - 1] = '\0';
  const char *name = strtok(text, " ");

  // "@<slot>": the profile the line is about; without it, the one chosen on the machine
  const uint8_t chosen = (uint8_t)m_.editor.settings().profile;
  uint8_t profile = chosen;
  if (name && name[0] == '@') {
    profile = profileIndexOfSlot((uint8_t)atoi(name + 1));
    if (line[0] != ' ' || name[1] < '0' || name[1] > '7' || name[2] || profileAt(profile).slot != (uint8_t)(name[1] - '0')) {
      consolePrintln("ERR unknown profile");
      return;
    }
    name = strtok(0, " ");
  }
  Settings view = m_.editor.settings();   // the settings as seen with that profile chosen
  view.switchProfile(profile);

  if (!name) {
    // The stop delays the machine learned come with the list and can be changed: the flow meters (one per profile) and the scale.
    float dropDelay, dropVolume;
    m_.host.firstDropValues(profile, dropDelay, dropVolume);
    const LearnedDelay delays[] = {
      {"flowstop", m_.host.flowStopDelay(profile)},
      {"scalestop", m_.extraction.scaleStopDelaySeconds()},
      {"barloss", m_.host.barLoss(profile)},
      {"dropdelay", dropDelay < 0.0f ? 0.0f : dropDelay},   // the two of the first drop stay last: left out when not used
      {"dropvolume", dropVolume < 0.0f ? 0.0f : dropVolume},
    };
    const uint8_t count = sizeof(delays) / sizeof(delays[0]) - (m_.host.usesFirstDrop(view, profile) ? 0 : 2);
    printRemoteSettings(view, delays, count, profileAt(chosen).slot);
    return;
  }
  const char *value = strtok(0, " ");
  if ((line[0] != ' ') || !value || strtok(0, " ")) {
    consolePrintln("ERR syntax: s <name> <value>");
    return;
  }
  if (m_.host.busy()) {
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
    if (m_.journal.writePending()) {
      m_.journal.write();   // the entry first: it was made with the old delay
    }
    m_.host.setLearnedValue(name, profile, seconds);
    printRemoteDelay(name, seconds);
    return;
  }

  switch (setRemoteSetting(view, name, value)) {
    case REMOTE_UNKNOWN_NAME:  consolePrintln("ERR unknown name");  return;
    case REMOTE_BAD_VALUE:     consolePrintln("ERR bad value");     return;
    case REMOTE_OUT_OF_RANGE:  consolePrintln("ERR out of range");  return;
    default:                   break;
  }

  if (m_.journal.writePending()) {
    m_.journal.write();   // the entry first: it was made with the old values
  }
  const Settings edited = view;
  view.switchProfile(chosen);   // back to the profile of the machine, with the change kept under the one edited
  m_.host.applyRemoteSettings(view, strcmp(name, "boiler") == 0);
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
  if (!name) {
    consolePrintln("CAL steps: c zero | c opv | c filter [level] | c stop");
    return;
  }
  if (strcmp(name, "stop") == 0) {
    if (!m_.host.stopCalibration("asked")) {
      consolePrintln("CAL nothing to stop");
    }
    return;
  }
  if (!m_.pressure.present()) {
    consolePrintln("ERR no pressure transducer (PRESSURE_SENSOR is off)");
    return;
  }
  if (!m_.pressure.valid()) {
    consolePrintln("ERR the pressure cannot be trusted (transducer fault)");
    return;
  }
  if (m_.calibration.active() || m_.host.busy() || m_.extraction.state() == EXTRACTION_ERROR_NO_WATER || m_.host.inStandby()) {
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
  if (step == PRESSURE_CAL_NONE) {
    consolePrintln("ERR unknown step");
    return;
  }
  const int level = value ? atoi(value) : 0;
  if (value && (level < PUMP_START_LEVEL || level > PUMP_LEVEL_FULL)) {
    consolePrintln("ERR bad level");
    return;
  }
  m_.host.noteActivity(now);   // no standby in the middle of it
  m_.calibration.start(step, now, m_.flow.getVolumeIn(), (uint8_t)level);
}

// The transducer reads 0 bar now (the user knows it: the machine at rest, the pressure let out by a flush): the ratio of its filtered
// pressure becomes the zero, kept in the EEPROM. Refused out of 0.4..0.6 V (a pressure left in the circuit, or another transducer).
void ConsoleCommands::calibratePressureZero() {
  const float before = m_.pressure.zeroRatio();
  const float ratio = before + m_.pressure.bar() * (PRESSURE_SPAN_RATIO / PRESSURE_FULL_SCALE_BAR);
  char line[96], was[12], now[12], bar[12];
  formatFixed(bar, sizeof(bar), m_.pressure.bar(), 2);
  if (!(ratio >= PRESSURE_ZERO_MIN_RATIO && ratio <= PRESSURE_ZERO_MAX_RATIO)) {
    snprintf(line, sizeof(line), "ERR zero refused: it reads %s bar, out of 0.4..0.6 V (pressure left in the circuit?)", bar);
    consolePrintln((const char *)line);
    return;
  }
  m_.pressure.setZeroRatio(ratio);
  m_.store.savePressureZero(ratio);
  formatFixed(was, sizeof(was), before * 100.0f, 2);   // in % of the 5 V
  formatFixed(now, sizeof(now), ratio * 100.0f, 2);
  snprintf(line, sizeof(line), "CAL ZERO %s %% of 5 V (was %s %%, it read %s bar)", now, was, bar);
  consolePrintln((const char *)line);
}
