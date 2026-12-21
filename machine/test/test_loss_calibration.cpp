// The correction of the loss by a weighing (volume/LossCalibration.h, step 1a of logs/architecture_plan.md, 2026-12-19): the math moved
// out of ParameterEditor (display/) into the machine with no change of behaviour. Checked against a copy of the code it replaced
// (ParameterEditor before 1a), value for value, on the cases of test_machine and a grid around them. How the machine uses it (CAL, the
// scale, the loss from 1 bar) is tested by calibration(), turnOverResult() and the weighed tests of test_machine.
#include <cstdio>
#include <cmath>
#include "src/config/Config.h"
#include "src/volume/LossCalibration.h"
#include "TestSupport.h"

// ParameterEditor::applyCalibration() before step 1a, the weight entered (calibrationValue_) given as an int16_t as it was
static float oldByCup(float corrected, float netMl, int16_t calibrationValue) {
  const float next = corrected + CALIBRATION_GAIN * (netMl - calibrationValue - corrected);
  return constrain(next, 0.0f, LOSS_MAX_ML);
}

// ParameterEditor::calibrateByWeight() before step 1a
static bool oldByWeight(float &corrected, float netMl, float weightG) {
  const float measured = netMl - weightG;
  if (fabsf(measured - corrected) < SCALE_CALIBRATION_MIN_ML) {
    return false;
  }
  const float next = corrected + SCALE_CALIBRATION_GAIN * (measured - corrected);
  corrected = constrain(next, 0.0f, LOSS_MAX_ML);
  return true;
}

static bool near(float a, float b) { return std::fabs(a - b) < 0.001f; }

int main() {
  // CAL entered by hand: the cases of calibration() and turnOverResult() of test_machine
  CHECK(near(LossCalibration::byCup(DEFAULT_LOSS_ML, 110.0f, 30), DEFAULT_LOSS_ML + CALIBRATION_GAIN * ((110.0f - 30) - DEFAULT_LOSS_ML)));
  CHECK(LossCalibration::byCup(50.0f, 300.0f, 0) == LOSS_MAX_ML);   // 300 ml for nothing in the cup: kept at the maximum
  CHECK(LossCalibration::byCup(50.0f, 20.0f, 40) == 0.0f);          // more in the cup than sent: never a negative loss
  CHECK(near(LossCalibration::byCup(10.0f, 45.0f, 30), 10.0f + CALIBRATION_GAIN * (15.0f - 10.0f)));   // the loss from 1 bar (barLoss)

  // The scale: under SCALE_CALIBRATION_MIN_ML nothing changes, else part of the way
  { float loss = 40.0f; CHECK(!LossCalibration::byWeight(loss, 80.2f, 40.0f) && loss == 40.0f); }
  { float loss = 40.0f; CHECK(LossCalibration::byWeight(loss, 90.0f, 40.0f) && near(loss, 40.0f + SCALE_CALIBRATION_GAIN * 10.0f)); }
  { float loss = 1.0f;  CHECK(LossCalibration::byWeight(loss, 30.0f, 60.0f) && loss == 0.0f); }
  { float loss = 199.0f; CHECK(LossCalibration::byWeight(loss, 900.0f, 0.0f) && loss == LOSS_MAX_ML); }

  // Value for value against the old code (the same float operations: equal, not only near)
  int differences = 0;
  for (int lossTenths = 0; lossTenths <= 2000; lossTenths += 37) {
    for (int net = -10; net <= 320; net += 7) {
      for (int16_t cup = 0; cup <= 99; cup += 3) {
        const float loss = lossTenths / 10.0f;
        if (LossCalibration::byCup(loss, net + 0.3f, cup) != oldByCup(loss, net + 0.3f, cup)) differences++;
        float a = loss, b = loss;
        const bool changedA = LossCalibration::byWeight(a, net + 0.3f, cup + 0.1f);
        const bool changedB = oldByWeight(b, net + 0.3f, cup + 0.1f);
        if (changedA != changedB || a != b) differences++;
      }
    }
  }
  CHECK(differences == 0);

  if (fails == 0) printf("test_loss_calibration: ALL OK\n");
  return fails ? 1 : 0;
}
