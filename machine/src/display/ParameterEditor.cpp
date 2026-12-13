// ParameterEditor.cpp: see ParameterEditor.h

#include "ParameterEditor.h"
#include "../Config.h"

void ParameterEditor::begin(const Settings &settings) {
  settings_ = settings;
  active_ = PARAMETER_VOLUME;
}

// A parameter the profile chosen does not use is not in the cycle (asked by the user 2026-12-08): pre-infusion and wait only for the
// profiles that take them ("menu"), the flow limit not for "Const Flow" either, no wait without a pre-infusion, no volume for
// "Manual". CAL only after an extraction.
bool ParameterEditor::available(ActiveParameter parameter) const {
  const ShotProfile &profile = profileAt((uint8_t)settings_.profile);
  switch (parameter) {
    case PARAMETER_VOLUME:           return style() != PROFILE_STYLE_MANUAL;   // "Time": its duration is there
    case PARAMETER_PREINFUSION:      return profile.menu;
    case PARAMETER_FLOW_LIMIT:       return profile.takesFlowLimit();
    case PARAMETER_PREINFUSION_WAIT: return settings_.usedPreinfusion() > 0;
    case PARAMETER_CALIBRATION:      return calibrationAvailable_;
    default:                         return true;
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

bool ParameterEditor::adjust(int16_t delta, bool steaming) {
  if (manualLike() && !timed() && active_ == PARAMETER_VOLUME) {
    return false;   // MANUAL: the volume is not a target, the field shows 0
  }

  int16_t *value;
  int16_t maxValue;
  int16_t minValue = VALUE_MIN;
  switch (active_) {
    case PARAMETER_VOLUME:
      value = &settings_.volume;
      maxValue = VOLUME_MAX;
      if (timed()) {   // the main parameter of the "Time" profile is its duration
        value = &settings_.timeSeconds;
        minValue = TIME_MIN_SECONDS;
        maxValue = TIME_MAX_SECONDS;
      }
      break;
    case PARAMETER_PREINFUSION:      value = &settings_.preinfusion;     maxValue = PREINFUSION_MAX_ML;            break;
    case PARAMETER_FLOW_LIMIT:       value = &settings_.flowLimit;       maxValue = FLOW_LIMIT_MAX_TENTHS;         break;
    case PARAMETER_PREINFUSION_WAIT: value = &settings_.preinfusionWait; maxValue = PREINFUSION_WAIT_MAX_SECONDS;  break;
    case PARAMETER_WARM:             value = &settings_.warm;            maxValue = WARM_MAX_ML;    minValue = WARM_MIN_ML;       break;
    case PARAMETER_FLUSH:            value = &settings_.flush;           maxValue = FLUSH_MAX_SECONDS; minValue = FLUSH_MIN_SECONDS; break;
    case PARAMETER_CALIBRATION:      value = &calibrationValue_;         maxValue = VOLUME_MAX;                    break;
    default:
      value = steaming ? &settings_.steamingTemperature : &settings_.temperature;
      maxValue = TEMPERATURE_MAX;
      break;
  }

  int16_t newValue = constrain(*value + delta, minValue, maxValue);
  // The pre-infusion: the notches of the encoder are not in the order of the values (Off, Auto, 1 ml, 2 ml...)
  if (active_ == PARAMETER_PREINFUSION) {
    const int16_t notch = (*value == PREINFUSION_AUTO) ? 1 : (*value == 0 ? 0 : *value + 1);
    const int16_t turned = constrain(notch + delta, 0, PREINFUSION_MAX_ML + 1);
    newValue = (turned == 0) ? 0 : (turned == 1 ? PREINFUSION_AUTO : turned - 1);
  }
  // The flow limit is 0 (off) or from FLOW_LIMIT_MIN_TENTHS to the maximum: no value in between
  if (active_ == PARAMETER_FLOW_LIMIT && newValue > 0 && newValue < FLOW_LIMIT_MIN_TENTHS) {
    newValue = (delta > 0) ? FLOW_LIMIT_MIN_TENTHS : 0;
  }
  if (newValue == *value) {
    return false;
  }
  *value = newValue;
  return true;
}

void ParameterEditor::offerCalibration(uint16_t estimateMl) {
  calibrationAvailable_ = true;
  calibrationValue_ = calibrationStart_ = estimateMl;
}

bool ParameterEditor::applyCalibration(float netMl, float *loss) {
  float &corrected = loss ? *loss : settings_.loss;
  const bool changed = calibrationChanged();
  if (changed) {
    const float next = corrected + CALIBRATION_GAIN * (netMl - calibrationValue_ - corrected);
    corrected = constrain(next, 0.0f, LOSS_MAX_ML);
  }
  calibrationAvailable_ = false;
  return changed;
}

bool ParameterEditor::calibrateByWeight(float netMl, float weightG, float *loss) {
  float &corrected = loss ? *loss : settings_.loss;
  const float measured = netMl - weightG;
  if (fabsf(measured - corrected) < SCALE_CALIBRATION_MIN_ML) {
    return false;   // close enough: no write of the EEPROM
  }
  const float next = corrected + SCALE_CALIBRATION_GAIN * (measured - corrected);
  corrected = constrain(next, 0.0f, LOSS_MAX_ML);
  return true;
}
