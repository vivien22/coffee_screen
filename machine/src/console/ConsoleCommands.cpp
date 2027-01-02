// ConsoleCommands.cpp: the answers to the commands of the serial console that the machine gives (see ConsoleCommands.h).

#include "ConsoleCommands.h"
#include "HeatLine.h"
#include "../common/config/Config.h"
#include "RemoteSettings.h"
#include "../core/storage/BootLog.h"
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
    char probe[240];
    m_.control.probeDiagnosis(probe, sizeof(probe));   // after the line of the performance trace: the probe, then the restarts
    consolePrintln((const char *)probe);
    for (uint8_t i = 0; m_.control.probeOutOfRangeLine(i, probe, sizeof(probe)); i++) {
      consolePrintln((const char *)probe);
    }
    bootLogPrint();
  }
  if (m_.console.encoderAsked()) {
    consoleStart(m_.control.flashQuiet());
    char line[120];
    CJMCU111::takeStatusLine(line, sizeof(line));   // the command e of the serial console: the counters start again
    consolePrintln((const char *)line);
  }
  if (m_.console.heatAsked()) {
    consoleStart(m_.control.flashQuiet());
    char line[32];
    heatLine(line, sizeof(line), m_.snapshot.temperatureValid, heatDegrees(m_.snapshot.celsius), m_.settings.boiler);   // (celsius: the probe minus the offset)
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

// Locked in "Descale" (ExtractionController::descaling()): why nothing but the start button does anything
const char *ConsoleCommands::busyAnswer() const {
  return m_.snapshot.descaling ? "ERR descaling: switch off and on to leave" : "ERR busy";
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
    const uint8_t count = sizeof(delays) / sizeof(delays[0]) - (usesFirstDrop(view) ? 0 : 2);
    printRemoteSettings(view, delays, count, profileAt(chosen).slot, m_.snapshot.waterSensor);
    return;
  }
  const char *value = strtok(0, " ");
  if ((line[0] != ' ') || !value || strtok(0, " ")) {
    consolePrintln("ERR syntax: s <name> <value>");
    return;
  }
  if (busy()) {
    consolePrintln(busyAnswer());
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
    if (!m_.control.setLearnedValue(name, profile, seconds)) {
      consolePrintln("ERR not saved");   // applied, but a block of the data flash could not be written: to be sent again
      return;
    }
    printRemoteDelay(name, seconds);
    return;
  }

  // "s @<slot> defaults 1": every setting of that profile, as the hold of the select button. The profile is always named: the one of the
  // machine may change between what the page shows and this line.
  const bool defaults = strcmp(name, "defaults") == 0;
  if (defaults && !explicitProfile) {
    consolePrintln("ERR syntax: s @<slot> defaults 1");
    return;
  }

  // The line is checked first, on the settings as they are: a refused line changes nothing
  const RemoteResult result = !defaults ? setRemoteSetting(view, name, value) : strcmp(value, "1") == 0 ? REMOTE_OK : REMOTE_BAD_VALUE;
  switch (result) {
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
  if (defaults) {
    view.resetProfile();
  } else {
    setRemoteSetting(view, name, value);
  }
  view.switchProfile(chosen);   // back to the profile of the machine, with the change kept under the one edited
  if (!m_.host.applyRemoteSettings(view, strcmp(name, "boiler") == 0)) {
    consolePrintln("ERR not saved");   // applied, but a block of the data flash could not be written: to be sent again
    return;
  }
  if (defaults) {
    consolePrintln("OK defaults 1");
    return;
  }
  view.switchProfile(profile);   // the answer is the value of the profile edited
  printRemoteSetting(view, name);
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
  if (m_.snapshot.machineOff) {
    answer("ERR ", offReason());
    return;
  }
  if (m_.snapshot.contactsLost && strcmp(name, "zero") != 0) {
    consolePrintln("ERR the buttons do not answer");   // (MachineControl::startCalibration())
    return;
  }
  if (m_.snapshot.calibrating || busy() || m_.snapshot.state == EXTRACTION_ERROR_NO_WATER || m_.snapshot.standby) {
    consolePrintln(busyAnswer());
    return;
  }

  if (strcmp(name, "zero") == 0) {
    zeroPressure();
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
    consolePrintln(m_.snapshot.descaling ? busyAnswer() : "VALVE refused (busy)");
    return;
  }
  consolePrintln(open ? "VALVE open" : "VALVE closed");
}

void ConsoleCommands::handleTraceLine(const char *line) {
  while (*line == ' ') {
    line++;
  }
  if (strcmp(line, "1") == 0 || strcmp(line, "0") == 0) {
    m_.control.traceBoiler(*line == '1');
  } else if (*line != '\0') {
    consolePrintln("ERR syntax: t 1|0 (the trace of the boiler)");
    return;
  }
  consolePrintln(m_.control.boilerTraced() ? "TRACE on" : "TRACE off");
}

// ------------------------------------------------------------
// The gestures of the user from the console (line g, asked by the user 2026-12-27), so that the machine can be driven from afar. The gesture
// goes to the interface, which makes it as the hand does: what it may do is decided there and in the control. Only what a gesture must do
// OTHERWISE from afar is refused here: nobody sees the machine, so nothing is a toggle. A start starts, a stop stops.

struct GestureLine {
  const char *text;   // what follows the letter, exactly
  RemoteGesture gesture;
};
static const GestureLine GESTURE_LINES[] = {
  {" start",   REMOTE_START},
  {" stop",    REMOTE_STOP},
  {" flush",   REMOTE_FLUSH},
  {" warm",    REMOTE_WARM},
  {" defaults", REMOTE_DEFAULTS},
  {" push",    REMOTE_PUSH},
  {" long",    REMOTE_LONG},
  {" steam 1", REMOTE_STEAM_ON},
  {" steam 0", REMOTE_STEAM_OFF},
};

// " turn 3", " turn -3", " turn +3": one or two digits and nothing after them. 0: it does not read so.
static int8_t parseTurn(const char *line) {
  if (strncmp(line, " turn ", 6) != 0) {
    return 0;
  }
  const char *text = line + 6;
  const bool left = *text == '-';
  if (*text == '-' || *text == '+') {
    text++;
  }
  int8_t steps = 0;
  uint8_t digits = 0;
  while (*text >= '0' && *text <= '9' && digits < 2) {
    steps = steps * 10 + (*text++ - '0');
    digits++;
  }
  if (digits == 0 || *text != '\0' || steps > GESTURE_TURN_MAX) {
    return 0;
  }
  return left ? -steps : steps;
}

void ConsoleCommands::handleGestureLine(const char *line) {
  RemoteGesture gesture = REMOTE_NONE;
  for (const GestureLine &known : GESTURE_LINES) {
    if (strcmp(line, known.text) == 0) {
      gesture = known.gesture;
    }
  }
  const int8_t steps = parseTurn(line);
  if (steps != 0) {
    gesture = REMOTE_TURN;
  }
  if (gesture == REMOTE_NONE) {
    char error[104];
    snprintf(error, sizeof(error), "ERR syntax: g start|stop|flush|warm|defaults|push|long|turn <1 to %d, - = left>|steam 1|0", GESTURE_TURN_MAX);
    consolePrintln((const char *)error);
    return;
  }

  if (m_.snapshot.machineOff && gesture != REMOTE_STOP) {
    answer("ERR ", offReason());   // (no gesture wakes it: MachineModes::wakeUp())
    return;
  }

  if (gesture_ != REMOTE_NONE) {
    sayGesture();   // the coffee that the turn before asked for is not read yet: this line does not wait for it
  }
  before_ = doing();
  describe(textBefore_);
  taresBefore_ = m_.snapshot.taresAsked;

  const bool runs = before_ >= DOING_PAUSED;
  const bool goesOn = (gesture == REMOTE_START && before_ == DOING_PAUSED) ||   // the coffee that waits for water is resumed
                      (gesture == REMOTE_WARM && before_ == DOING_FLUSH);       // the flush becomes a warm up, as under a long push
  if (gesture == REMOTE_STOP && m_.snapshot.pauseReason >= PAUSE_NO_SENSOR) {
    answer("OK ", textBefore_);   // which fault, also once it is over: the screen only says "Error"
  } else if (m_.snapshot.descaling && gesture != REMOTE_START && !(gesture == REMOTE_STOP && before_ == DOING_EXTRACTION)) {
    answer("", busyAnswer());
  } else if (gesture == REMOTE_STOP && !runs) {
    answer("OK nothing to stop: ", textBefore_);
  } else if ((gesture == REMOTE_START || gesture == REMOTE_FLUSH || gesture == REMOTE_WARM) && runs && !goesOn) {
    answer("ERR busy: ", textBefore_);
  } else if (gesture == REMOTE_STEAM_ON && before_ == DOING_STEAMING) {
    answer("OK ", textBefore_);
  } else {
    gesture_ = gesture;
    m_.host.gesture(gesture, steps);
  }
}

void ConsoleCommands::answerGesture() {
  if (gesture_ == REMOTE_NONE || m_.host.gestureGoingOn()) {
    return;
  }
  // The past coffee that a turn reached is read once the turns have paused (PAST_COFFEE_SETTLE_MS): only then is it known which one it is
  if (gesture_ == REMOTE_TURN && m_.snapshot.pastCoffee.open && !m_.snapshot.pastCoffee.ready) {
    return;
  }
  consoleStart(m_.control.flashQuiet());   // the state now: the gesture may have started the pump
  sayGesture();
}

// What came of the gesture: read on the machine as it is after it, never supposed
void ConsoleCommands::sayGesture() {
  const RemoteGesture gesture = gesture_;
  gesture_ = REMOTE_NONE;
  const Doing now = doing();
  char text[DOING_SIZE];
  describe(text);

  const bool wokeUp = before_ == DOING_STANDBY && now != DOING_STANDBY;
  const bool inSettings = before_ == DOING_EDIT || before_ == DOING_SETTINGS;
  switch (gesture) {
    case REMOTE_STOP:
      answer(m_.snapshot.descaling && now == DOING_PAUSED ? "OK " : now >= DOING_PAUSED ? "ERR not stopped: " : "OK stopped: ", text);
      return;

    case REMOTE_STEAM_ON:
      if (now == DOING_STEAMING) {
        answer("OK ", text);
      } else if (now < DOING_PAUSED && !m_.snapshot.settlePending && m_.snapshot.tankEmpty) {
        answer("ERR tank empty");
      } else if (now < DOING_PAUSED && !m_.snapshot.settlePending && m_.snapshot.contactsLost) {
        answer("ERR the buttons do not answer");
      } else {
        answer("OK steaming asked, it waits for the end of: ", text);
      }
      return;

    case REMOTE_STEAM_OFF:
      answer("OK steam off: ", text);
      return;

    case REMOTE_START:
    case REMOTE_FLUSH:
    case REMOTE_WARM:
      if (now == (gesture == REMOTE_START ? DOING_EXTRACTION : gesture == REMOTE_WARM ? DOING_WARM : DOING_FLUSH)) {
        answer("OK ", text);
        return;
      }
      if (gesture != REMOTE_FLUSH || !inSettings) {
        answer("ERR ", refusal(gesture, now));
        return;
      }
      break;   // the select button in the settings mode: an edit starts or is validated

    case REMOTE_DEFAULTS:
      if (before_ == DOING_SETTINGS) {
        answer(m_.snapshot.settlePending ? "ERR last drops counted: " : "OK defaults: ", text);
        return;
      }
      break;

    default:
      break;
  }

  if (wokeUp) {
    answer("ERR ", refusal(gesture, now));
  } else if (gesture == REMOTE_PUSH && m_.snapshot.taresAsked != taresBefore_) {
    answer("OK tare asked");
  } else {
    answer(strcmp(text, textBefore_) != 0 ? "OK " : "ERR nothing changed: ", text);
  }
}

// What the programme of a utility waits for (from PAUSE_WAND_CLOSED on)
static const char *pauseText(PauseReason reason) {
  static const char *const WAITS[] = {"open the wand", "low flow", "fill the tank", "close the wand",   // in the order of PauseReason
                                      "transducer fault", "pump dimmer fault", "buttons fault"};
  return WAITS[reason - PAUSE_WAND_CLOSED];
}

// Why the gesture did not do what it is for. The control does not say it (its requests answer nothing): it is read on the state.
const char *ConsoleCommands::refusal(RemoteGesture gesture, Doing now) const {
  if (before_ == DOING_STANDBY) {
    return "standby: woken, nothing else done";
  }
  if (now == DOING_STEAMING) {
    return "steaming";
  }
  if (now == DOING_LOCKED) {
    return "pressure lock: restart the machine";
  }
  if (now == DOING_NO_WATER) {
    return "no water error: g start clears it";
  }
  if (before_ == DOING_NO_WATER) {
    return "no water error cleared, nothing started";
  }
  if (gesture == REMOTE_WARM && (now == DOING_SETTINGS || now == DOING_EDIT)) {
    return "settings mode";
  }
  if (gesture == REMOTE_WARM && m_.host.interfaceState().draft.utility) {
    return "no warm up with a cleaning program";   // (MachineControl::startWarm())
  }
  if (gesture == REMOTE_FLUSH && m_.host.interfaceState().draft.utility) {
    return "no flush with a cleaning program";   // (MachineControl::startFlush())
  }
  if (gesture == REMOTE_START && m_.snapshot.pauseReason >= PAUSE_NO_SENSOR) {
    return pauseText(m_.snapshot.pauseReason);
  }
  if (gesture == REMOTE_START && m_.host.interfaceState().draft.utility && !m_.snapshot.pressureValid) {
    return "no pressure to trust for a cleaning program";   // (MachineControl::startExtraction())
  }
  if (gesture != REMOTE_FLUSH && m_.snapshot.settlePending) {
    return "last drops counted";   // (a flush may start then)
  }
  if (m_.snapshot.tankEmpty) {
    return "tank empty";
  }
  if (m_.snapshot.contactsLost) {
    return "the buttons do not answer";
  }
  if (gesture == REMOTE_START && m_.snapshot.pressureLost && m_.host.interfaceState().draft.needsPressure()) {
    return "pressure lost: check the transducer";
  }
  if (gesture == REMOTE_START && !m_.snapshot.temperatureValid && !m_.host.interfaceState().draft.utility) {
    return "probe fault: restart the machine";
  }
  return "not started";
}

ConsoleCommands::Doing ConsoleCommands::doing() const {
  const MachineSnapshot &s = m_.snapshot;
  if (s.standby)     return DOING_STANDBY;   // first: whatever else is true, the next gesture only wakes
  if (s.steaming)    return DOING_STEAMING;
  if (s.calibrating) return DOING_CALIBRATION;
  if (s.cooldown)    return DOING_COOLDOWN;
  if (s.active) {
    return s.noWaterError || s.programmePaused ? DOING_PAUSED : s.state == EXTRACTION_FLUSHING ? DOING_FLUSH : s.state == EXTRACTION_WARMING ? DOING_WARM : DOING_EXTRACTION;
  }
  if (s.pressureLocked) return DOING_LOCKED;
  if (s.noWaterError)   return DOING_NO_WATER;

  const InterfaceState ui = m_.host.interfaceState();
  if (ui.settingsMode)   return ui.editing ? DOING_EDIT : DOING_SETTINGS;
  if (s.settlePending)   return DOING_DROPS;
  if (ui.profileScreen)  return DOING_PROFILES;
  if (s.pastCoffee.open) return DOING_PAST_COFFEE;
  return DOING_REST;
}

// The contacts lost come first: the position of the ON/OFF switch is then only the last one read, and switching it on does nothing
const char *ConsoleCommands::offReason() const {
  return m_.snapshot.contactsLost ? "the buttons do not answer" : "the machine is switched off";
}

void ConsoleCommands::describe(char (&text)[DOING_SIZE]) const {
  static const char *const WORDS[] = {   // in the order of Doing
    "standby", "steaming, ", "pressure lock, ", "no water error, ", "last drops counted", "edit ", "settings ", "choosing profile ", "past coffee",
    "rest, profile ",
    "paused, no water", "extraction", "warm up", "flush", "cooldown", "calibration"
  };
  const Doing now = doing();
  const InterfaceState ui = m_.host.interfaceState();
  const size_t used = snprintf(text, DOING_SIZE, "%s", !m_.snapshot.machineOff ? WORDS[now] : m_.snapshot.contactsLost ? offReason() : "switched off");
  char *more = text + used;
  const size_t room = DOING_SIZE - used;

  switch (now) {
    case DOING_STEAMING:
      remoteSettingText(ui.draft, "steamtemp", more, room);
      break;
    case DOING_EDIT:
    case DOING_SETTINGS:
    case DOING_NO_WATER:   // a turn changes the parameter selected there too
    case DOING_LOCKED:
      if (!remoteSettingText(ui.draft, ui.parameter, more, room)) {
        snprintf(more, room, "%s %d", ui.parameter, ui.cupGrams);
      }
      break;
    case DOING_PROFILES:
    case DOING_REST:
      snprintf(more, room, "%s%s", profileAt(ui.draft.chosenProfile()).shortName, ui.draft.utility && m_.snapshot.basketMissing ? ", no basket" : "");
      break;
    case DOING_PAST_COFFEE:
      if (m_.snapshot.pastCoffee.ready) {
        snprintf(more, room, " #%u", (unsigned)m_.snapshot.pastCoffee.number);
      }
      break;
    case DOING_EXTRACTION:
      if (m_.snapshot.pressureAdjustable) {
        char bar[8];
        formatFixed(bar, sizeof(bar), m_.snapshot.pressureTargetBar, 1);
        snprintf(more, room, ", pressure %s bar", bar);
      } else if (m_.snapshot.utility) {   // not a coffee: said by its name
        describeProgramme(text, "");
      }
      break;
    case DOING_PAUSED:
      if (m_.snapshot.programmePaused && ui.profileScreen) {
        snprintf(text, DOING_SIZE, "paused, choosing profile %s", profileAt(ui.draft.chosenProfile()).shortName);
      } else if (m_.snapshot.programmePaused && m_.snapshot.pauseReason != PAUSE_NO_WATER) {   // (no water: said already)
        describeProgramme(text, "paused, ");
      }
      break;
    default:
      break;
  }
}

// The programme of a utility: what it waits for, else the water or the time left (of the phase or of all of it, as on the screen)
void ConsoleCommands::describeProgramme(char (&text)[DOING_SIZE], const char *before) const {
  const MachineSnapshot &s = m_.snapshot;
  const char *name = profileAt(m_.host.interfaceState().draft.chosenProfile()).shortName;
  if (s.pauseReason >= PAUSE_WAND_CLOSED) {
    snprintf(text, DOING_SIZE, "%s%s, %s", before, name, pauseText(s.pauseReason));
  } else {
    const bool water = s.preinfusionTenths > 0;
    snprintf(text, DOING_SIZE, "%s%s, %u %s left", before, name, (unsigned)(water ? (s.preinfusionTenths + 9) / 10 : s.phaseSecondsLeft), water ? "ml" : "s");
  }
}

void ConsoleCommands::answer(const char *head, const char *text) {
  char line[96];
  snprintf(line, sizeof(line), "%s%s", head, text);
  consolePrintln((const char *)line);
}

// "c zero": the control takes the zero or refuses it (MachineControl::zeroPressure()), what came of it is said here
void ConsoleCommands::zeroPressure() {
  const PressureZeroAnswer zero = m_.control.zeroPressure();
  char line[96], was[12], now[12], bar[12];
  formatFixed(bar, sizeof(bar), zero.bar, 2);
  formatFixed(was, sizeof(was), zero.before * 100.0f, 2);   // in % of the 5 V
  formatFixed(now, sizeof(now), zero.ratio * 100.0f, 2);

  if (!zero.accepted) {
    snprintf(line, sizeof(line), "ERR zero refused: it reads %s bar, out of 0.4..0.6 V (pressure left in the circuit?)", bar);
  } else if (!zero.stored) {
    snprintf(line, sizeof(line), "ERR CAL ZERO not stored: the EEPROM did not take %s %% of 5 V", now);
  } else {
    snprintf(line, sizeof(line), "CAL ZERO %s %% of 5 V (was %s %%, it read %s bar)", now, was, bar);
  }
  consolePrintln((const char *)line);
}
