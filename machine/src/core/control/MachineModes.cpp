// MachineModes.cpp: the steaming mode, the cooldown of the boiler and the standby (see MachineModes.h).

#include "MachineModes.h"
#include "../../common/config/Config.h"

// ------------------------------------------------------------
// Steaming mode

// A move of the steam switch. Like any action it counts as activity and wakes the machine up; unlike the first push of a
// button, closing it is handled at once (the position of the switch says what is wanted). Opening it leaves the steaming mode,
// and withdraws a request that was still waiting.
void MachineModes::steamSwitched(bool closed) {
  if (switchedOff_) {
    return;   // the position of the switch at the restart is not a move
  }
  wakeUp();
  steamAsked_ = closed;
  if (!steamAsked_ && steaming_) {
    leaveSteaming(millis());   // (the gestures come before the pass reads its `now`: this time is never later than it)
  }
}

// The steaming mode starts only when nothing is going on: no extraction (its flush included), its end shown, and the water
// that comes after the stop counted (in the steaming mode the extraction is not updated any more). Its end is shown because the machine
// asks this after ScreenFeed::showExtraction() (CoffeeMachine::updateScreen()). True: it has started.
bool MachineModes::enterSteamingWhenFree(uint32_t now) {
  // No steam with a utility (the owner, 2027-01-02): the cooldown that follows it runs the pump at full power with the valve open, and the blind basket may
  // be in place. Dropped, not kept for the end of the programme or for another profile: the switch has to be moved again
  if (m_.settings.utility || m_.extraction.descaling()) {
    steamAsked_ = false;
  }
  if (!steamAsked_ || m_.extraction.isActive() || m_.extraction.settlePending() || m_.calibration.active()) {
    return false;   // a pressure calibration runs the pump, which the steaming mode would leave without its extraction step: it ends first
  }
  steamAsked_ = false;   // once: after the timeout, the switch has to be moved again
  if (m_.host.waterRefused()) {
    return false;   // refused for good: water added later must not make the boiler heat to the steaming temperature by itself
  }
  noteActivity(now);
  enterSteaming();
  return true;
}

// Forgotten: back to the brewing, through the cooldown as when the switch is opened
void MachineModes::checkSteamTimeout(uint32_t now) {
  const uint32_t steamTimeout = (uint32_t)m_.settings.steamTimeoutMinutes * 60000UL;
  if (steaming_ && steamTimeout > 0 && (uint32_t)(now - lastActivityAt_) >= steamTimeout) {
    leaveSteaming(now);
  }
}

// The steaming mode (the steam switch): the heater regulates the steaming temperature, there is no extraction (it is not
// updated: the start button does nothing; the flow sensors go on being read), and the screen shows the temperature alone. What was being set
// is validated by the interface, which sees the mode start in the same pass (UserInterface::followMachine()).
void MachineModes::enterSteaming() {
  stopCooldown();
  steaming_ = true;
  m_.host.applySetpoint();   // the one of the mode that starts
}

// Back to the brewing through the cooldown: the boiler is at the steaming temperature, far above the brewing one. Cold water goes through it
// and out of the grouphead in pulses until the probe is near the brewing setpoint (see BoilerCooldown.h); it also refills what the steam
// took. The steaming screen stays meanwhile.
// The machine wakes up for it: the timeout may come during the standby (a standby shorter than the timeout), and the pump must not
// run behind the welcome picture or a dark screen, where the start button would only wake the machine instead of stopping it.
// now: the one of the pass when it is the timeout. The time of the last action comes from it: updateStandby() compares the two later in the
// same pass, and an action even 1 ms after `now` would look 49 days old (the subtraction wraps): the standby at once.
void MachineModes::leaveSteaming(uint32_t now) {
  wakeUp();
  steaming_ = false;
  m_.host.applySetpoint();   // the brewing one
  if (m_.host.waterRefused()) {
    // No water for a cooldown: the boiler cools by itself, the heater being off as long as the probe is too far above the setpoint
    // (HEATER_OVERHEAT_C). The brewing screen comes back at once, its blinking drop says why. No standby right behind it.
    noteActivity(now);
    return;
  }
  cooldown_.begin(now, m_.flow.getVolumeIn());
  updateCooldown(now);   // already cool (a short steaming): its last step at once (the pump on, the valve closed)
}

// ------------------------------------------------------------
// Cooldown of the boiler

void MachineModes::updateCooldown(uint32_t now) {
  if (!cooldown_.active()) {
    return;
  }
  noteActivity(now);
  const float setpoint = m_.settings.temperature + m_.settings.tempOffset;
  cooldown_.update(now, m_.flow.getVolumeIn(), m_.temperature.isValid(), m_.temperature.celsius(), setpoint);

  // The valve stays open for the whole cooldown but its last step (closed, the pump on), the pump follows the pulses; both off at the end
  m_.extraction.setCooldownPump(cooldown_.valveOpen(), cooldown_.pumpOn());

  if (!cooldown_.active() && cooldown_.end() == COOLDOWN_NO_WATER) {
    m_.extraction.setNoWaterError();   // the drop blinks until the start button, as after an extraction
  }
}

void MachineModes::stopCooldown() {
  if (cooldown_.active()) {
    cooldown_.stop();
    m_.extraction.setCooldownPump(false, false);
  }
}

// The water that goes through the boiler: that of the cooldown and that of a calibration (c flow open) while the valve is open (out of the
// grouphead), else the flow In - Out of the extraction (ExtractionController::inflowMlPerSec()). The heater is allowed during a
// calibration: its water is heated as the one of an extraction, it is not a cooldown.
float MachineModes::inflowMlPerSec() const {
  const bool cooldownWater = cooldown_.active() && cooldown_.valveOpen();
  const bool calibrationWater = m_.calibration.pumpLevel() > 0 && m_.calibration.valveOpen();   // (level 0 when none is active)

  return cooldownWater || calibrationWater ? m_.extraction.netFlowMlPerSec() : m_.extraction.inflowMlPerSec();
}

// ------------------------------------------------------------
// Standby

// An extraction counts as activity (the user actions are counted where they are polled).
// The time since the last action is signed: an action stamped after the `now` of the pass (a fresh millis()) means "no time has passed", where
// an unsigned difference would wrap to 49 days and bring the standby at once. Every stamp is meant to come from that `now`: this is a
// second barrier. Its cost, accepted by the user (2026-12-24): after 24.8 days without any action, the standby disabled, then enabled
// again, it can come late.
// The time since the standby began needs none: standbySince_ is always the `now` of an earlier pass.
void MachineModes::updateStandby(uint32_t now) {
  longIdle_ = idleFor(now, RESTART_IDLE_MS);
  if (switchedOff_) {
    return;
  }
  const Settings &settings = m_.settings;
  const int32_t standbyAfter = (int32_t)settings.standbyMinutes * 60000L;
  if (m_.extraction.isActive() || m_.extraction.descaling()) {   // (the standby would give the coffee back)
    noteActivity(now);
    wakeUp();
  } else if (!standby_ && standbyAfter > 0 && (int32_t)(now - lastActivityAt_) >= standbyAfter) {
    standby_ = true;
    standbySince_ = now;   // (the welcome picture replaces the screen: ParameterPanel::followModes())
  } else if (standby_ && settings.screenOffMinutes > 0 &&
             (uint32_t)(now - standbySince_) >= (uint32_t)settings.screenOffMinutes * 60000UL) {
    screenOff_ = true;
  }
}

// The end of the standby: the heater works again (and the real screen comes back: ParameterPanel::followModes()).
void MachineModes::wakeUp() {
  if (switchedOff_) {
    return;
  }
  standby_ = false;
  screenOff_ = false;
}

// The machine is switched off. The steaming mode ends without its cooldown: the pump has no mains, and nothing may start it.
void MachineModes::switchOff(uint32_t now) {
  stopCooldown();
  steamAsked_ = false;
  if (steaming_) {
    steaming_ = false;
    m_.host.applySetpoint();
  }
  standby_ = true;
  screenOff_ = true;
  standbySince_ = now;
  switchedOff_ = true;
}
