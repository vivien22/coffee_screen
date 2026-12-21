/*
  LossCalibration: the correction of the loss (the water that stays in the puck and leaves at the backflush, see Config.h) by a
  weighing of the cup. Two ways, same idea: the loss of this extraction is measured (In - Out - weight of the cup), and the loss kept
  moves part of the way toward it, so that one odd cup does not throw it off.

  - byCup(): the weight entered by hand in CAL (CoffeeMachine::cupWeightEntered()), gain CALIBRATION_GAIN.
  - byWeight(): the cup weighed by the scale (CoffeeMachine::calibrateByWeight()), on every cup, so gentler: SCALE_CALIBRATION_GAIN,
    and only when the measured loss differs by SCALE_CALIBRATION_MIN_ML at least (no write of the EEPROM for nothing).

  The loss stays between 0 and LOSS_MAX_ML either way. The same math corrects the loss counted from 1 bar (barLoss): the caller gives
  that one and its net water instead.

  Why here (step 1a of logs/architecture_plan.md, 2026-12-19): the correction of the loss is the machine's business, not the screen's.
  It was in ParameterEditor (then in display/), which now only keeps what is entered in CAL; CoffeeMachine computes the loss with this and
  hands it back to the editor (ParameterEditor::setLoss()).

  Pure logic (no state, no drawing): test/test_loss_calibration.cpp.
*/

#pragma once
#include "../config/Config.h"   // CALIBRATION_GAIN, SCALE_CALIBRATION_GAIN, SCALE_CALIBRATION_MIN_ML, LOSS_MAX_ML (and constrain, fabsf)

class LossCalibration {
  public:
    // The loss after a cup weighed by hand: netMl is In - Out of the extraction, cupG the weight entered in CAL (1 g = 1 ml).
    static float byCup(float loss, float netMl, float cupG) {
      const float next = loss + CALIBRATION_GAIN * (netMl - cupG - loss);
      return constrain(next, 0.0f, LOSS_MAX_ML);
    }

    // The cup weighed by the scale (weightG): loss is moved when the measured one (netMl - weightG) is far enough from it.
    // True when it changed (the caller saves it).
    static bool byWeight(float &loss, float netMl, float weightG) {
      const float measured = netMl - weightG;
      if (fabsf(measured - loss) < SCALE_CALIBRATION_MIN_ML) {
        return false;   // close enough: no write of the EEPROM
      }
      const float next = loss + SCALE_CALIBRATION_GAIN * (measured - loss);
      loss = constrain(next, 0.0f, LOSS_MAX_ML);
      return true;
    }
};
