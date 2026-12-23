// ScreenRig: a ScreenController with the ParameterEditor and the ParameterPanel the machine gives it, for the tests of the screen
// alone and tools/display/render_screens.cpp.
//
// The screen does not own the settings being edited: the user interface does (ui/ParameterEditor), and it changes them through
// ui/ParameterPanel (the editor first, then the screen told); the screen reads them through the DraftView the editor is
// (display/DraftView.h). The rig gives these tests the calls of a screen that would hold its settings
// (begin(settings), selectNextParameter(), adjustActiveParameter()...) and does them exactly as the machine does, through the panel.
// It is a ScreenController: the functions of the tests that take a `ScreenController &` take it as it is.

#pragma once
#include "src/user/display/ScreenController.h"
#include "src/user/ui/ParameterEditor.h"
#include "src/user/ui/ParameterPanel.h"

struct ScreenRig : ScreenController {
  ParameterEditor editor;
  ParameterPanel panel{editor, *this};

  void begin(const Settings &settings) { panel.begin(settings); }
  const Settings &settings() const { return editor.settings(); }
  ActiveParameter activeParameter() const { return editor.active(); }

  void selectNextParameter() { panel.selectNextParameter(); }
  void selectVolume() { panel.selectVolume(); }
  void moveSelection(int16_t steps) { panel.moveSelection(steps); }
  bool adjustActiveParameter(int16_t delta) { return panel.adjustActiveParameter(delta); }
  bool selectProfile(int16_t delta) { return panel.selectProfile(delta); }
  void applySettings(const Settings &settings) { panel.applySettings(settings); showReady(); }   // (the target: ScreenFeed::showTarget())
  void enterSteaming() { panel.enterSteaming(); }
  void leaveSteaming(bool cooldown = false) { panel.leaveSteaming(cooldown); }
  void endCooldown() { panel.endCooldown(); }

  // The ring of the settings mode, as ScreenFeed::showStatus() gives it on every pass
  void showSettingsRing(bool editing) {
    if (editing) {
      showSettingsGauge(editor.gaugePart());
    } else {
      showSettingsParts(editor.cycleCount(), editor.cyclePlace());
    }
  }

  // CAL, as UserInterface::validateCalibration() and the machine do it
  void offerCalibration(uint16_t estimateMl) { editor.offerCalibration(estimateMl); }
  bool calibrationAvailable() const { return editor.calibrationAvailable(); }
  bool calibrationChanged() const { return editor.calibrationChanged(); }
  uint8_t calibrationWeight() const { return (uint8_t)editor.calibrationValue(); }
  void setLoss(float loss) { editor.setLoss(loss); }
  void closeCalibration(bool weightEntered) { panel.closeCalibration(weightEntered); }
};
