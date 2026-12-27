// ParameterEditor.cpp: see ParameterEditor.h

#include "ParameterEditor.h"
#include "../../common/config/Config.h"

void ParameterEditor::begin(const Settings &settings) {
  settings_ = settings;
  active_ = PARAMETER_VOLUME;
}

// A parameter the profile chosen does not use is not in the cycle (asked by the user 2026-12-08): pre-infusion and wait only for the
// profiles that take them ("menu"), the flow limit not for a constant flow either, the pressure only for the one that holds one ("Flat"), no wait without a pre-infusion, no volume for
// "Manual". CAL only after an extraction. Never asked for a utility: it has no settings mode (UserInterface::toggleSettingsMode()).
bool ParameterEditor::available(ActiveParameter parameter) const {
  const ShotProfile &profile = profileAt((uint8_t)settings_.profile);
  switch (parameter) {
    case PARAMETER_VOLUME:           return style() != PROFILE_STYLE_MANUAL;   // "Time": its duration is there
    case PARAMETER_PREINFUSION:      return profile.menu;
    case PARAMETER_FLOW_LIMIT:       return profile.takesFlowLimit();
    case PARAMETER_PRESSURE:         return profile.takesPressure();
    case PARAMETER_PREINFUSION_WAIT: return profile.menu && settings_.preinfusion > 0;
    case PARAMETER_CALIBRATION:      return calibrationAvailable_;
    default:                         return true;
  }
}

const char *ParameterEditor::activeName() const {
  switch (active_) {
    case PARAMETER_VOLUME:           return timed() ? "time" : "volume";
    case PARAMETER_PREINFUSION:      return "preml";
    case PARAMETER_FLOW_LIMIT:       return "flowlimit";
    case PARAMETER_PRESSURE:         return "pressure";
    case PARAMETER_PREINFUSION_WAIT: return "prewait";
    case PARAMETER_WARM:             return "warm";
    case PARAMETER_FLUSH:            return "flush";
    case PARAMETER_CALIBRATION:      return "cal";
    default:                         return "temp";
  }
}

ActiveParameter ParameterEditor::next() const {
  ActiveParameter next = active_;
  do {
    next = (ActiveParameter)((next + 1) % PARAMETER_COUNT);
  } while (!available(next));
  return next;
}

ActiveParameter ParameterEditor::moved(ActiveParameter from, int16_t steps) const {
  ActiveParameter result = from;
  const int16_t notches = steps < 0 ? -steps : steps;
  const int16_t direction = steps < 0 ? PARAMETER_COUNT - 1 : 1;   // - 1 modulo the count
  for (int16_t i = 0; i < notches; i++) {
    do {
      result = (ActiveParameter)((result + direction) % PARAMETER_COUNT);
    } while (!available(result));
  }
  return result;
}

uint8_t ParameterEditor::availableBefore(uint8_t end) const {
  uint8_t count = 0;
  for (uint8_t parameter = 0; parameter < end; parameter++) {
    count += available((ActiveParameter)parameter);
  }
  return count;
}

const int16_t &ParameterEditor::value(bool steaming) const {
  switch (active_) {
    case PARAMETER_VOLUME:           return timed() ? settings_.timeSeconds : settings_.volume;   // "Time": its main parameter is its duration
    case PARAMETER_PREINFUSION:      return settings_.preinfusion;
    case PARAMETER_FLOW_LIMIT:       return settings_.flowLimit;
    case PARAMETER_PRESSURE:         return settings_.pressureBar;
    case PARAMETER_PREINFUSION_WAIT: return settings_.preinfusionWait;
    case PARAMETER_WARM:             return settings_.warm;
    case PARAMETER_FLUSH:            return settings_.flush;
    case PARAMETER_CALIBRATION:      return calibrationValue_;
    default:                         return steaming ? settings_.steamingTemperature : settings_.temperature;
  }
}

ParameterEditor::Limits ParameterEditor::limits(bool steaming) const {
  switch (active_) {
    case PARAMETER_VOLUME:
      if (timed()) {
        return {TIME_MIN_SECONDS, TIME_MAX_SECONDS};
      }
      return {VALUE_MIN, VOLUME_MAX};
    case PARAMETER_PREINFUSION:      return {0, PREINFUSION_MAX_ML + 1};   // (notches: "Off", "Auto", then the volumes)
    case PARAMETER_FLOW_LIMIT:       return {VALUE_MIN, FLOW_LIMIT_MAX_TENTHS};
    case PARAMETER_PRESSURE:         return {PRESSURE_TARGET_MIN_BAR, PRESSURE_TARGET_MAX_BAR};
    case PARAMETER_PREINFUSION_WAIT: return {VALUE_MIN, PREINFUSION_WAIT_MAX_SECONDS};
    case PARAMETER_WARM:             return {WARM_MIN_ML, WARM_MAX_ML};
    case PARAMETER_FLUSH:            return {FLUSH_MIN_SECONDS, FLUSH_MAX_SECONDS};
    case PARAMETER_CALIBRATION:      return {VALUE_MIN, VOLUME_MAX};
    default:
      if (steaming) {
        return {VALUE_MIN, TEMPERATURE_MAX};
      }
      return {BREWING_TEMPERATURE_MIN, BREWING_TEMPERATURE_MAX};
  }
}

// The pre-infusion: the notches of the encoder are not in the order of the values (Off, Auto, 1 ml, 2 ml...)
int16_t ParameterEditor::notchOf(int16_t value) const {
  if (active_ != PARAMETER_PREINFUSION || value == 0) {
    return value;
  }
  return value == PREINFUSION_AUTO ? 1 : value + 1;
}

int16_t ParameterEditor::valueOf(int16_t notch) const {
  if (active_ != PARAMETER_PREINFUSION || notch == 0) {
    return notch;
  }
  return notch == 1 ? PREINFUSION_AUTO : notch - 1;
}

uint16_t ParameterEditor::gaugePart() const {
  const Limits range = limits(false);   // (no settings mode while steaming)
  const int16_t notch = notchOf(value(false));
  const int16_t place = constrain(notch, range.min, range.max) - range.min;
  return (int32_t)place * SETTINGS_GAUGE_FULL / (range.max - range.min);
}

bool ParameterEditor::adjust(int16_t delta, bool steaming) {
  if (manualLike() && !timed() && active_ == PARAMETER_VOLUME) {
    return false;   // MANUAL: the volume is not a target, the field shows 0
  }

  int16_t &current = const_cast<int16_t &>(value(steaming));   // (a member of this object, which is not const here)
  const Limits range = limits(steaming);
  int16_t newValue = valueOf(constrain(notchOf(current) + delta, range.min, range.max));
  // The flow limit is 0 (off) or from FLOW_LIMIT_MIN_TENTHS to the maximum: no value in between
  if (active_ == PARAMETER_FLOW_LIMIT && newValue > 0 && newValue < FLOW_LIMIT_MIN_TENTHS) {
    newValue = (delta > 0) ? FLOW_LIMIT_MIN_TENTHS : 0;
  }
  if (newValue == current) {
    return false;
  }
  current = newValue;
  return true;
}

void ParameterEditor::resetProfile() {
  settings_.apply(profileDefaults(settings_.slot()));
  if (timed()) {
    settings_.timeSeconds = profileTimeSeconds();
  }
}

void ParameterEditor::offerCalibration(uint16_t estimateMl) {
  calibrationAvailable_ = true;
  calibrationValue_ = calibrationStart_ = estimateMl;
}
