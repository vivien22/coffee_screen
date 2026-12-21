// MachineModes.cpp: the steaming mode, the cooldown of the boiler and the standby (see MachineModes.h).

#include "MachineModes.h"
#include "../Config.h"
#include "../Debug.h"

// ------------------------------------------------------------
// Steaming mode

// A move of the steam switch. Like any action it counts as activity and wakes the machine up; unlike the first push of a
// button, closing it is handled at once (the position of the switch says what is wanted). Opening it leaves the steaming mode,
// and withdraws a request that was still waiting.
void MachineModes::steamSwitched(bool closed) {
  wakeUp();
  steamAsked_ = closed;
  if (!steamAsked_ && steaming_) {
    leaveSteaming();
  }
}

// The steaming mode starts only when nothing is going on: no extraction (its flush included), its end shown, and the water
// that comes after the stop counted (in the steaming mode the extraction is not updated any more). Its end is shown because the machine
// asks this after ScreenFeed::showExtraction() (CoffeeMachine::updateScreen()). True: it has started.
bool MachineModes::enterSteamingWhenFree(uint32_t now) {
  if (!steamAsked_ || m_.extraction.isActive() || m_.extraction.settlePending() || m_.calibration.active()) {
    return false;   // a pressure calibration runs the pump, and the steaming mode no longer updates the flow it watches: it ends first
  }
  steamAsked_ = false;   // once: after the timeout, the switch has to be moved again
  lastActivityAt_ = now;
  enterSteaming();
  return true;
}

// Forgotten: back to the brewing, through the cooldown as when the switch is opened
void MachineModes::checkSteamTimeout(uint32_t now) {
  const uint32_t steamTimeout = (uint32_t)m_.editor.settings().steamTimeoutMinutes * 60000UL;
  if (steaming_ && steamTimeout > 0 && (uint32_t)(now - lastActivityAt_) >= steamTimeout) {
    leaveSteaming();
  }
}

// The steaming mode (the steam switch): the heater regulates the steaming temperature, there is no extraction (it is not
// updated: no volume is read, the start button does nothing), and the screen shows the temperature alone. What was being set
// is validated first (and the mode of the machine stays as it is).
void MachineModes::enterSteaming() {
  m_.host.endSettingsMode();
  stopCooldown();
  m_.host.saveSettings();
  steaming_ = true;
  m_.panel.enterSteaming();
  m_.host.saveSettings();   // the setpoint of the mode that starts
}

// Back to the brewing through the cooldown: the boiler is at the steaming temperature, far above the brewing one. Cold water goes through it
// and out of the grouphead in pulses until the probe is near the brewing setpoint (see BoilerCooldown.h); it also refills what the steam
// took. The steaming screen stays meanwhile, COOLDOWN in place of STEAM.
void MachineModes::leaveSteaming() {
  m_.host.saveSettings();
  steaming_ = false;
  m_.feed.dropResult();
  m_.host.saveSettings();   // the brewing setpoint
  m_.panel.leaveSteaming(true);
  cooldown_.begin(millis(), m_.flow.getVolumeIn());
  updateCooldown(millis());   // already cool (a short steaming): over at once, the pump never starts
}

// ------------------------------------------------------------
// Cooldown of the boiler

void MachineModes::updateCooldown(uint32_t now) {
  if (!cooldown_.active()) {
    return;
  }
  lastActivityAt_ = now;
  const float setpoint = m_.editor.settings().temperature + m_.editor.settings().tempOffset;
  cooldown_.update(now, m_.flow.getVolumeIn(), m_.temperature.isValid(), m_.temperature.celsius(), setpoint);

  // The valve stays open for the whole cooldown but its last step (closed, the pump on), the pump follows the pulses; both off at the end
  m_.extraction.setCooldownPump(cooldown_.valveOpen(), cooldown_.pumpOn());

  // One line a second, to tune the COOLDOWN_* values on the machine
  if ((uint32_t)(now - cooldownTraceAt_) >= 1000UL) {
    cooldownTraceAt_ = now;
    DEBUG_PRINT(F("Cooldown probe ")); DEBUG_PRINT(m_.temperature.celsius()); DEBUG_PRINT(F(" anticipated ")); DEBUG_PRINT(cooldown_.anticipatedC());
    DEBUG_PRINT(F(" recent ml ")); DEBUG_PRINT(cooldown_.recentMl()); DEBUG_PRINT(F(" pump ")); DEBUG_PRINTLN(cooldown_.pumpOn());
  }

  if (!cooldown_.active()) {
    DEBUG_PRINT(F("Cooldown end ")); DEBUG_PRINT((int)cooldown_.end()); DEBUG_PRINT(F(" water ml ")); DEBUG_PRINTLN(cooldown_.waterMl());
    if (cooldown_.end() == COOLDOWN_NO_WATER) {
      m_.extraction.setNoWaterError();   // the drop blinks until the start button, as after an extraction
    }
    m_.panel.endCooldown();
  }
}

void MachineModes::stopCooldown() {
  if (cooldown_.active()) {
    cooldown_.stop();
    m_.extraction.setCooldownPump(false, false);
    m_.panel.endCooldown();
  }
}

// The water that goes through the boiler: that of the cooldown while its valve is open (out of the grouphead), else the flow In - Out of
// the extraction (ExtractionController::inflowMlPerSec())
float MachineModes::inflowMlPerSec() const {
  return cooldown_.active() && cooldown_.valveOpen() ? m_.extraction.netFlowMlPerSec() : m_.extraction.inflowMlPerSec();
}

// ------------------------------------------------------------
// Standby

// An extraction counts as activity (the user actions are counted where they are polled).
void MachineModes::updateStandby(uint32_t now) {
  const Settings &settings = m_.editor.settings();
  const uint32_t standbyAfter = (uint32_t)settings.standbyMinutes * 60000UL;
  if (m_.extraction.isActive()) {
    lastActivityAt_ = now;
    wakeUp();
  } else if (!standby_ && standbyAfter > 0 && (uint32_t)(now - lastActivityAt_) >= standbyAfter) {
    standby_ = true;
    standbySince_ = now;
    m_.screen.enterStandby();   // the welcome picture replaces the screen
  } else if (standby_ && settings.screenOffMinutes > 0 &&
             (uint32_t)(now - standbySince_) >= (uint32_t)settings.screenOffMinutes * 60000UL) {
    m_.screen.standbyScreenOff();
  }
}

// The end of the standby: the heater works again and the real screen comes back (see ScreenController::leaveStandby()).
void MachineModes::wakeUp() {
  if (standby_) {
    standby_ = false;
    m_.screen.leaveStandby();
  }
}
