#include "ProfileReader.h"
#include <float.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "AsciiFoldTable.h"
#include "JsonText.h"

static const double SETPOINT_MAX_BAR = 11.0;    // the safety stops the machine at 12
static const double PHASE_MAX_S = 600.0;

// ------------------------------------------------------------
// OwnedProfile

void OwnedProfile::clear() {
  profile_ = ShotProfile();   // zeros
  for (ProfilePhase &phase : profile_.phases) {
    phase.kind = PROFILE_KIND_BREW;   // as the empty phases of Profiles.h
  }
  id_[0] = label_[0] = shortName_[0] = 0;
  memset(phaseNames_, 0, sizeof(phaseNames_));
  pointToNames();
}

void OwnedProfile::pointToNames() {
  profile_.id = id_;
  profile_.label = label_;
  profile_.shortName = shortName_;
  for (uint8_t i = 0; i < PROFILE_MAX_PHASES; i++) {
    profile_.phases[i].name = i < profile_.phaseCount ? phaseNames_[i] : 0;
  }
}

OwnedProfile &OwnedProfile::operator=(const OwnedProfile &other) {
  if (this != &other) {
    profile_ = other.profile_;
    memcpy(id_, other.id_, sizeof(id_));
    memcpy(label_, other.label_, sizeof(label_));
    memcpy(shortName_, other.shortName_, sizeof(shortName_));
    memcpy(phaseNames_, other.phaseNames_, sizeof(phaseNames_));
    pointToNames();
  }
  return *this;
}

// ------------------------------------------------------------
// The words of the JSON

struct Word {
  const char *text;
  uint8_t value;
};

static const Word KINDS[] = { { "preinfusion", PROFILE_KIND_PREINFUSION }, { "brew", PROFILE_KIND_BREW } };
static const Word TRANSITIONS[] = {
  { "instant", PROFILE_TRANSITION_INSTANT }, { "linear", PROFILE_TRANSITION_LINEAR }, { "ease-in", PROFILE_TRANSITION_EASE_IN },
  { "ease-out", PROFILE_TRANSITION_EASE_OUT }, { "ease-in-out", PROFILE_TRANSITION_EASE_IN_OUT }
};
static const Word RAMPS[] = { { "time", PROFILE_RAMP_TIME }, { "volumetric", PROFILE_RAMP_CUP }, { "pumped", PROFILE_RAMP_PUMPED } };
static const Word TARGETS[] = {
  { "pumped", PROFILE_TARGET_PUMPED }, { "volumetric", PROFILE_TARGET_VOLUMETRIC }, { "resistance", PROFILE_TARGET_RESISTANCE },
  { "pressure", PROFILE_TARGET_PRESSURE }, { "flow", PROFILE_TARGET_FLOW }
};
static const Word OPERATORS[] = { { "gte", PROFILE_OP_GTE }, { "lte", PROFILE_OP_LTE } };
static const Word PUMPS[] = {
  { "flow", PROFILE_PUMP_FLOW }, { "constant-flow", PROFILE_PUMP_CONSTANT_FLOW }, { "pressure", PROFILE_PUMP_PRESSURE }
};

template <size_t N> static bool findWord(const Word (&words)[N], JsonValue text, uint8_t &value) {
  for (const Word &word : words) {
    if (text.isText(word.text)) {
      value = word.value;
      return true;
    }
  }
  return false;
}

// ------------------------------------------------------------
// The names: the font of the screen is ASCII, the accents are removed (ascii_text() of the converter)

// What a character leaves, "" for nothing. one: where a single character is written
static const char *folded(uint32_t character, char (&one)[2]) {
  one[0] = one[1] = 0;
  if (character < 0x80) {
    one[0] = (char)character;
  } else {
    size_t low = 0, high = sizeof(ASCII_FOLD_ONE) / sizeof(ASCII_FOLD_ONE[0]);
    while (low < high) {
      const size_t middle = (low + high) / 2;
      if (ASCII_FOLD_ONE[middle] >> 8 < character) {
        low = middle + 1;
      } else {
        high = middle;
      }
    }
    if (low < sizeof(ASCII_FOLD_ONE) / sizeof(ASCII_FOLD_ONE[0]) && ASCII_FOLD_ONE[low] >> 8 == character) {
      one[0] = (char)(ASCII_FOLD_ONE[low] & 0xFF);
    } else {
      for (const AsciiFoldSeveral &several : ASCII_FOLD_SEVERAL) {
        if (several.code == character) {
          return several.kept;   // (letters, digits, dots and brackets only: nothing to replace below)
        }
      }
    }
  }
  if (one[0] == '\\') {
    one[0] = 0;
  } else if (one[0] == '"') {
    one[0] = '\'';
  }
  return one;
}

// ------------------------------------------------------------
// ProfileReader: one reading. Every step returns false once the refusal is written

struct ProfileReader {
  const ProfileSlots *slots;
  OwnedProfile &into;
  ProfileRefusal &why;
  int8_t phaseIndex;                         // -1 outside the phases
  bool rampHasLength[PROFILE_MAX_PHASES];    // read before the rounding to a float

  bool refuse(const char *field, const char *format, ...);

  bool name(JsonValue text, const char *field, char *to, size_t size);
  bool number(JsonValue value, const char *field, bool optional, double &to);
  bool rounded(double value, const char *field, float &to);

  bool readPump(JsonValue pump, const ProfilePhase *before, ProfilePhase &phase);
  bool readTransition(JsonValue transition, ProfilePhase &phase);
  bool readTarget(JsonValue target, uint8_t index, ProfileTarget &to);
  bool readTargets(JsonValue targets, ProfilePhase &phase);
  bool checkResistance(const ProfilePhase &phase);
  bool readPhase(JsonValue json, const ProfilePhase *before, ProfilePhase &phase);
  bool checkRampStart(uint8_t index);
  bool checkUtility();
  bool readId(JsonValue id, const char *fileName);
  bool readNames(JsonValue json);
  bool readSlot(JsonValue slot);
  bool readFile(const char *text, size_t length, const char *fileName);
  bool read(const char *text, size_t length, const char *fileName);
};

bool ProfileReader::refuse(const char *field, const char *format, ...) {
  why.phase = phaseIndex;
  if (phaseIndex >= 0) {
    snprintf(why.field, sizeof(why.field), "phases.%d%s%s", phaseIndex, field[0] ? "." : "", field);
  } else {
    snprintf(why.field, sizeof(why.field), "%s", field);
  }
  va_list values;
  va_start(values, format);
  vsnprintf(why.why, sizeof(why.why), format, values);
  va_end(values);
  return false;
}

// A text that must be there -> its ASCII characters
bool ProfileReader::name(JsonValue text, const char *field, char *to, size_t size) {
  if (text.type() != JSON_STRING) {
    return refuse(field, "a text is needed");
  }
  JsonCharacters characters(text);
  uint32_t character;
  size_t length = 0;
  while (characters.next(character)) {
    char one[2];
    if (character < 0x20 || character == 0x7F) {
      return refuse(field, "a control character (a line end, a tab...) cannot be in a name");
    }
    for (const char *kept = folded(character, one); *kept; kept++) {
      if (length + 1 >= size) {
        return refuse(field, "too long: %u characters at most", (unsigned)(size - 1));
      }
      to[length++] = *kept;
    }
  }
  to[length] = 0;
  return true;
}

// optional: 0 when it is not there. null is refused, there or not
bool ProfileReader::number(JsonValue value, const char *field, bool optional, double &to) {
  to = 0.0;
  if (optional && !value.exists()) {
    return true;
  }
  if (value.type() != JSON_NUMBER) {
    return refuse(field, "a number is needed");
  }
  to = value.number();
  return isfinite(to) || refuse(field, "the number is too big");
}

// To the nearest float, as the compiler does with the constants of Profiles.h
bool ProfileReader::rounded(double value, const char *field, float &to) {
  if (fabs(value) > FLT_MAX) {
    return refuse(field, "the number is too big");
  }
  to = (float)value;
  return true;
}

static bool holdsPressure(const ProfilePhase *phase) {
  return phase && phase->pump.mode == PROFILE_PUMP_PRESSURE;
}

// before: the phase before this one, 0 for the first
bool ProfileReader::readPump(JsonValue pump, const ProfilePhase *before, ProfilePhase &phase) {
  if (pump.type() != JSON_OBJECT) {
    double level;
    if (!number(pump, "pump", false, level)) {
      return false;
    }
    if (level < 0.0 || level > 100.0 || level != floor(level)) {
      return refuse("pump", "the level of the pump is a whole number from 0 to 100");
    }
    phase.pump.mode = PROFILE_PUMP_LEVEL;
    phase.pump.level = (uint8_t)level;
    return true;
  }

  if (!findWord(PUMPS, pump.member("target"), phase.pump.mode)) {
    return refuse("pump.target", "not supported: flow, pressure or constant-flow");
  }
  double flow, pressure;
  if (!number(pump.member("flow"), "pump.flow", true, flow) || !number(pump.member("pressure"), "pump.pressure", true, pressure)) {
    return false;
  }
  if (phase.pump.mode == PROFILE_PUMP_FLOW && flow == -1.0) {   // GaggiMate: "maintain flow"
    if (!holdsPressure(before)) {
      return refuse("pump.flow", "-1 holds the flow of the phase before, which must be a phase that regulates a pressure");
    }
    phase.pump.mode = PROFILE_PUMP_HELD_FLOW;
    flow = 0.0;
  }
  if (flow < 0.0) {
    return refuse("pump.flow", "0 or more is needed");
  }
  if (pressure < 0.0 || pressure > SETPOINT_MAX_BAR) {
    return refuse("pump.pressure", "from 0 to 11 bar (the safety stops the machine at 12)");
  }
  return rounded(flow, "pump.flow", phase.pump.flowMlPerS) && rounded(pressure, "pump.pressure", phase.pump.pressureBar);
}

bool ProfileReader::readTransition(JsonValue transition, ProfilePhase &phase) {
  if (!transition.exists()) {
    return true;   // INSTANT, over the time: the zeros of an empty phase
  }
  if (transition.type() != JSON_OBJECT) {
    return refuse("transition", "an object { } is needed");
  }
  const JsonValue kind = transition.member("type"), over = transition.member("target");
  if (kind.exists() && !findWord(TRANSITIONS, kind, phase.transition)) {
    return refuse("transition.type", "not supported: instant, linear, ease-in, ease-out or ease-in-out");
  }
  if (over.exists() && !findWord(RAMPS, over, phase.rampOver)) {
    return refuse("transition.target", "a transition follows time, volumetric or pumped");
  }
  double duration;
  if (!number(transition.member("duration"), "transition.duration", true, duration)) {
    return false;
  }
  if (duration < 0.0) {
    return refuse("transition.duration", "0 or more is needed");
  }
  if (phase.transition == PROFILE_TRANSITION_INSTANT) {
    duration = 0.0;
    phase.rampOver = PROFILE_RAMP_TIME;
  }
  rampHasLength[phaseIndex] = duration > 0.0;
  phase.adaptive = transition.member("adaptive").truthy() ? 1 : 0;
  return rounded(duration, "transition.duration", phase.transitionSeconds);
}

bool ProfileReader::readTarget(JsonValue target, uint8_t index, ProfileTarget &to) {
  char field[24];
  snprintf(field, sizeof(field), "targets.%u", (unsigned)index);
  if (target.type() != JSON_OBJECT || !findWord(TARGETS, target.member("type"), to.type)) {
    return refuse(field, "the type must be pumped, volumetric, pressure, flow or resistance");
  }
  const JsonValue comparison = target.member("operator"), value = target.member("value");

  if (to.type == PROFILE_TARGET_RESISTANCE) {   // no threshold: nothing is needed, nothing else than 0 is taken
    const bool zero = !value.exists() || ((value.type() == JSON_NUMBER || value.type() == JSON_BOOLEAN) && !value.truthy());
    if ((comparison.exists() && !comparison.isText("gte")) || !zero) {
      return refuse(field, "resistance takes no operator and no value");
    }
    return true;
  }

  if (!findWord(OPERATORS, comparison, to.op)) {
    return refuse(field, "the operator must be gte or lte");
  }
  double threshold;
  snprintf(field, sizeof(field), "targets.%u.value", (unsigned)index);
  return number(value, field, false, threshold) && rounded(threshold, field, to.value);
}

bool ProfileReader::readTargets(JsonValue targets, ProfilePhase &phase) {
  // (an empty text or object has nothing in it either: the converter takes them)
  if (!targets.exists() || ((targets.type() == JSON_STRING || targets.type() == JSON_OBJECT) && !targets.truthy())) {
    return true;
  }
  if (targets.type() != JSON_LIST) {
    return refuse("targets", "a list [ ] is needed");
  }
  const uint16_t count = targets.count();
  if (count > PROFILE_MAX_TARGETS) {
    return refuse("targets", "%u targets: %u at most", (unsigned)count, (unsigned)PROFILE_MAX_TARGETS);
  }
  for (JsonValue target = targets.first(); target.exists(); target = target.next()) {
    if (!readTarget(target, phase.targetCount, phase.targets[phase.targetCount])) {
      return false;
    }
    phase.targetCount++;
  }
  return true;
}

// The firmware watches the puck in a pre-infusion whose pump runs, nowhere else
bool ProfileReader::checkResistance(const ProfilePhase &phase) {
  if (!phase.find(PROFILE_TARGET_RESISTANCE)) {
    return true;
  }
  if (phase.kind != PROFILE_KIND_PREINFUSION || !phase.pumpRuns()) {
    return refuse("targets", "resistance is for a preinfusion phase whose pump runs");
  }
  if (phase.durationSeconds == 0) {
    return refuse("duration", "a phase that ends when the puck resists needs a longest duration (the puck may never resist)");
  }
  if (into.profile_.menu && phase.find(PROFILE_TARGET_PUMPED)) {
    return refuse("targets", "pumped and resistance are the two choices of one setting of the menu: keep one of them");
  }
  return true;
}

bool ProfileReader::readPhase(JsonValue json, const ProfilePhase *before, ProfilePhase &phase) {
  if (json.type() != JSON_OBJECT) {
    return refuse("", "an object { } is needed");
  }
  if (!name(json.member("name"), "name", into.phaseNames_[phaseIndex], PROFILE_PHASE_NAME_SIZE)) {
    return false;
  }
  if (!findWord(KINDS, json.member("phase"), phase.kind)) {
    return refuse("phase", "not supported: preinfusion or brew");
  }
  const JsonValue valve = json.member("valve"), adjustable = json.member("adjustable");
  if (!valve.exists() || valve.type() == JSON_NULL) {
    return refuse("valve", "1 (open) or 0 (closed) is needed");
  }
  phase.valve = valve.truthy() ? 1 : 0;

  double duration;
  if (!number(json.member("duration"), "duration", true, duration)) {
    return false;
  }
  if (duration < 0.0 || duration > PHASE_MAX_S || duration != floor(duration)) {
    return refuse("duration", "a whole number of seconds from 0 to 600 is needed");
  }
  phase.durationSeconds = (uint16_t)duration;

  if (!readTransition(json.member("transition"), phase) || !readPump(json.member("pump"), before, phase)) {
    return false;
  }
  if (adjustable.exists() && adjustable.type() != JSON_BOOLEAN) {
    return refuse("adjustable", "true or false is needed");
  }
  phase.adjustable = adjustable.isTrue() ? 1 : 0;
  if (phase.adjustable && !holdsPressure(&phase)) {
    return refuse("adjustable", "only for a phase that holds a pressure");
  }
  return readTargets(json.member("targets"), phase) && checkResistance(phase);
}

// A ramp that follows the water needs water to start: from a setpoint of 0 the pump stays off and the ramp never moves (see
// check_ramp_start() of the converter, and core/control/PhaseSetpoint.h for where the machine starts a ramp from)
bool ProfileReader::checkRampStart(uint8_t index) {
  const ProfilePhase *phases = into.profile_.phases;
  const ProfilePhase &phase = phases[index];
  if (phase.rampOver == PROFILE_RAMP_TIME) {   // (that of an INSTANT transition too)
    return true;
  }
  if (!rampHasLength[index] && !phase.find(phase.rampOver == PROFILE_RAMP_CUP ? PROFILE_TARGET_VOLUMETRIC : PROFILE_TARGET_PUMPED)) {
    return true;   // nothing says how much water: it follows the time
  }
  if (into.profile_.menu) {
    return refuse("transition.target", "no ramp over the water with \"menu\": true: its settings may leave it without water to start");
  }
  const bool pressure = phase.pump.mode == PROFILE_PUMP_PRESSURE;
  if (!pressure && phase.pump.mode != PROFILE_PUMP_FLOW) {
    return true;   // a pump without a setpoint has no ramp
  }

  bool starts = false;
  for (uint8_t i = 0; i < index; i++) {
    if (phase.adaptive) {   // from the measure: no flow right after a phase with the pump off
      starts = starts || (phases[i].pumpRuns() && (pressure || i + 1 == index));
    } else {                // from the last setpoint of the same kind
      const bool samePressure = phases[i].pump.mode == PROFILE_PUMP_PRESSURE;
      starts = starts || (phases[i].pump.mode != PROFILE_PUMP_LEVEL && samePressure == pressure);
    }
  }
  return starts || refuse("transition.target", "a ramp over the water from 0 never moves: put a phase whose pump runs before it and make it adaptive, "
                                               "or follow the time");
}

// Its phases end on their time or on the water pumped, the time being then the safety; with the pump off, a duration of 0 waits for the start button (not
// the last one: nothing would follow). Nothing is counted in a cup, and it has no settings
bool ProfileReader::checkUtility() {
  if (into.profile_.menu) {
    return refuse("menu", "a utility has no settings: it must be false");
  }
  for (uint8_t i = 0; i < into.profile_.phaseCount; i++) {
    const ProfilePhase &phase = into.profile_.phases[i];
    phaseIndex = (int8_t)i;
    if (phase.durationSeconds == 0 && (phase.pumpRuns() || i + 1 == into.profile_.phaseCount)) {
      return refuse("duration", "needed in a utility, but to wait for the start button: the pump off, before another phase");
    }
    for (uint8_t j = 0; j < phase.targetCount; j++) {
      if (phase.targets[j].type != PROFILE_TARGET_PUMPED || !phase.pumpRuns()) {
        return refuse("targets", "the only one of a utility is pumped, in a phase whose pump runs");
      }
    }
  }
  phaseIndex = -1;
  return true;
}

static bool isLetter(uint32_t c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }
static bool isDigit(uint32_t c) { return c >= '0' && c <= '9'; }

// The id of the file, else the name of the file without its extension
bool ProfileReader::readId(JsonValue id, const char *fileName) {
  char *to = into.id_;
  size_t length = 0;
  if (id.truthy()) {
    if (id.type() != JSON_STRING) {
      return refuse("id", "a text is needed");
    }
    JsonCharacters characters(id);
    uint32_t character;
    while (characters.next(character)) {
      if (length + 1 >= sizeof(into.id_)) {
        return refuse("id", "too long: %u characters at most", (unsigned)(sizeof(into.id_) - 1));
      }
      to[length++] = character < 0x80 ? (char)character : '?';   // (refused below)
    }
  } else {
    const char *dot = strrchr(fileName, '.');
    length = dot && dot != fileName ? (size_t)(dot - fileName) : strlen(fileName);
    if (length >= sizeof(into.id_)) {
      return refuse("id", "none, and the name of the file is too long: %u characters at most", (unsigned)(sizeof(into.id_) - 1));
    }
    memcpy(to, fileName, length);
  }
  to[length] = 0;

  bool good = isLetter((uint8_t)to[0]);
  for (size_t i = 0; i < length; i++) {
    good = good && (isLetter((uint8_t)to[i]) || isDigit((uint8_t)to[i]) || to[i] == '_');
  }
  return good || refuse("id", "a letter, then letters, digits and _");
}

bool ProfileReader::readNames(JsonValue json) {
  const JsonValue label = json.member("label"), shortName = json.member("shortName");
  if (!name(label, "label", into.label_, sizeof(into.label_)) ||
      !name(shortName.truthy() ? shortName : label, "shortName", into.shortName_, sizeof(into.shortName_))) {
    return false;
  }
  if (into.shortName_[0] == 0) {
    return refuse("shortName", "1 to %u characters are needed (without it, the label is taken)", (unsigned)(sizeof(into.shortName_) - 1));
  }
  for (const char *c = into.shortName_; *c; c++) {
    if (!isLetter((uint8_t)*c) && !isDigit((uint8_t)*c) && *c != ' ' && *c != '/') {
      return refuse("shortName", "only letters, digits, spaces and / (the font of the screen)");
    }
  }
  return true;
}

bool ProfileReader::readSlot(JsonValue json) {
  ShotProfile &profile = into.profile_;
  const bool given = json.exists() && json.type() != JSON_NULL;
  double slot = 0.0;
  if (given) {
    slot = json.isWholeNumber() ? json.number() : -1.0;
    if (slot < 0.0 || slot >= PROFILE_SLOTS) {
      return refuse("slot", "a whole number from 0 to %u is needed", (unsigned)(PROFILE_SLOTS - 1));
    }
  } else if (!profile.utility) {
    if (!slots) {
      return refuse("slot", "a slot from 0 to %u is needed (its number in the data flash)", (unsigned)(PROFILE_SLOTS - 1));
    }
    const uint8_t own = slots->slotOf(profile.id), next = own != PROFILE_NO_SLOT ? own : slots->nextFree();
    if (next == PROFILE_NO_SLOT) {
      return refuse("slot", "no slot is left for a new profile: remove one first");
    }
    slot = next;
  }
  profile.slot = (uint8_t)slot;

  // "current_auto" is what the machine goes back to when a profile is gone
  const bool isAuto = strcmp(profile.id, PROFILE_AUTO_ID) == 0;
  if (isAuto && (profile.slot != 0 || !profile.menu || profile.utility)) {
    return refuse("slot", PROFILE_AUTO_ID " must have the slot 0 and \"menu\": true, and cannot be a utility");
  }
  if (profile.utility) {
    return true;   // nothing is kept under it
  }
  if (!isAuto && profile.slot == 0) {
    return refuse("slot", "0 is the slot of " PROFILE_AUTO_ID);
  }
  switch (slots ? slots->check(profile.id, profile.slot) : PROFILE_SLOT_OK) {
    case PROFILE_SLOT_CHANGED:
      return refuse("slot", "the slot of a profile never changes: this one has %u", (unsigned)slots->slotOf(profile.id));
    case PROFILE_SLOT_TAKEN:
      return refuse("slot", "%u belongs to another profile", (unsigned)profile.slot);
    default:
      return true;
  }
}

bool ProfileReader::readFile(const char *text, size_t length, const char *fileName) {
  if (length > PROFILE_TEXT_MAX) {
    return refuse("", "the file is too long: %u bytes at most", (unsigned)PROFILE_TEXT_MAX);
  }
  size_t where;
  const char *problem = checkJson(text, length, where);
  if (problem) {
    return refuse("", "not a JSON object: %s (byte %u)", problem, (unsigned)where);
  }

  const JsonValue json = JsonValue::root(text), phases = json.member("phases");
  ShotProfile &profile = into.profile_;
  const uint16_t count = phases.count();
  if (phases.type() != JSON_LIST || count < 1 || count > PROFILE_MAX_PHASES) {
    return refuse("phases", "a list of 1 to %u phases is needed", (unsigned)PROFILE_MAX_PHASES);
  }
  profile.menu = json.member("menu").truthy() ? 1 : 0;
  profile.utility = json.member("utility").truthy() ? 1 : 0;
  const JsonValue temperature = json.member("temperature");
  profile.unheated = profile.utility && temperature.type() == JSON_NUMBER && temperature.number() == 0.0 ? 1 : 0;
  for (JsonValue phase = phases.first(); phase.exists(); phase = phase.next()) {
    phaseIndex = (int8_t)profile.phaseCount;
    ProfilePhase *to = &profile.phases[profile.phaseCount];
    if (!readPhase(phase, phaseIndex > 0 ? to - 1 : 0, *to)) {
      return false;
    }
    profile.phaseCount++;
  }
  for (uint8_t i = 0; i < profile.phaseCount; i++) {
    phaseIndex = (int8_t)i;
    if (!checkRampStart(i)) {
      return false;
    }
  }
  phaseIndex = -1;

  if (!readId(json.member("id"), fileName) || !readNames(json) || (profile.utility && !checkUtility()) || !readSlot(json.member("slot"))) {
    return false;
  }
  into.pointToNames();
  return true;
}

bool ProfileReader::read(const char *text, size_t length, const char *fileName) {
  into.clear();
  why.phase = -1;
  why.field[0] = why.why[0] = 0;
  if (readFile(text, length, fileName)) {
    return true;
  }
  into.clear();   // never a profile read by half
  return false;
}

bool readProfile(const char *text, size_t length, const char *fileName, const ProfileSlots *slots, OwnedProfile &into, ProfileRefusal &why) {
  ProfileReader reader = { slots, into, why, -1, {} };
  return reader.read(text, length, fileName);
}
