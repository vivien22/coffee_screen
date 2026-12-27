// UserInput.cpp: the gestures of the encoder, the two buttons and the steam switch, turned into events for the machine.

#include "UserInput.h"
#include "../../common/config/Config.h"

static_assert(SETTINGS_RESET_HOLD_MS < SETTINGS_MODE_TIMEOUT_MS, "the settings mode is not left during the hold (its push is an action)");

UserInput::UserInput() :
  encoder_(PIN_ENCODER_GA, PIN_ENCODER_GB, LONG_PUSH_MS, 0),   // 0: no double push to wait for, a short push is reported at once
  selectButton_(PIN_SELECT_BUTTON),
  startButton_(PIN_START_BUTTON),
  steamSwitch_(PIN_STEAM_SWITCH)
{
}

void UserInput::begin() {
  encoder_.begin();
  selectButton_.begin();
  startButton_.begin();   // a button that is held at power-up does nothing
  steamSwitch_.begin();   // a switch that is closed at power-up does nothing
}

void UserInput::send(UserInputHost &host, UserEventType type, uint32_t at, int32_t value) {
  UserEvent event;
  event.type = type;
  event.value = value;
  event.at = at;
  host.userEvent(event);
}

// The encoder is polled on every pass: its debounce / click state machine needs it.
void UserInput::poll(UserInputHost &host) {
  pollRemote(host);   // first: the console judged it on this very state, a "g start" can then only start. The hand comes after and has the last word
  pollEncoder(host);
  send(host, USER_ENCODER_HOLD, millis(), (int32_t)encoder_.holdProgressMs());   // (LONG_PUSH_MS at most: 0 once the long push fired)
  pollSelectButton(host);
  pollResetHold(host);
  pollStartButton(host);
  pollSteamSwitch(host);
}

bool UserInput::settingsTimedOut(uint32_t now, uint32_t lastActivityAt) const {
  return settingsMode_ && (uint32_t)(now - lastActivityAt) >= SETTINGS_MODE_TIMEOUT_MS;
}

void UserInput::pollEncoder(UserInputHost &host) {
  byte leftSteps = 0;
  byte rightSteps = 0;
  PushEvent pushEvent = PUSH_NONE;

  if (encoder_.update(leftSteps, rightSteps, pushEvent)) {
    encoderMoved(host, leftSteps, rightSteps, pushEvent);
  }
}

// The turns of the encoder and its pushes: the long one enters and leaves the settings mode, a short one only leaves it, or leaves
// the profile screen with the profile shown (the long one does nothing there), or elsewhere tares the scale. While the machine is in
// standby, the first action only wakes it up: it is not handled.
void UserInput::encoderMoved(UserInputHost &host, byte leftSteps, byte rightSteps, PushEvent pushEvent) {
  const bool profileScreen = host.profileScreen();
  const bool push = pushEvent == PUSH_LONG || (pushEvent != PUSH_NONE && (settingsMode_ || profileScreen));
  const bool tarePush = pushEvent == PUSH_SHORT && !push;   // elsewhere a short push tares the scale (asked by the user 2026-12-08)
  if (leftSteps == 0 && rightSteps == 0 && !push && !tarePush) {
    return;
  }

  const uint32_t now = millis();   // any action wakes the machine up...
  if (host.inStandby()) {
    send(host, USER_WAKE, now);
    return;                        // ...and is not handled
  }

  if (push) {
    if (profileScreen) {
      // A short push validates the choice. The long one does nothing there: a turn stopped half way through a detent
      // looks exactly like a held button (Ga low, Gb high), and it would open the settings mode while a profile is being chosen.
      send(host, pushEvent != PUSH_LONG ? USER_PROFILE_CHOSEN : USER_ACTIVITY, now);
      return;
    }
    send(host, USER_SETTINGS_TOGGLE, now);
    return;
  }
  if (tarePush) {
    send(host, USER_TARE, now);
  }

  const int16_t delta = ((int16_t)rightSteps - (int16_t)leftSteps) * ENCODER_STEP;
  if (delta != 0) {
    // settings mode, navigation: the turn moves to another parameter
    send(host, settingsMode_ && !settingsEditing_ ? USER_NAVIGATE : USER_PARAMETER_STEP, now, delta);
  }
}

// The select button, read on every pass. What a push does depends on the mode:
//   normal: the flush starts at the push itself (no wait for the release). Held LONG_PUSH_MS, or pushed a second time within
//           DOUBLE_PUSH_MS of the release, the flush turns into a warm up (the pump keeps running). A push during a flush or a warm
//           up stops it, and does nothing else.
//   settings mode (long push of the encoder): a push starts the edit of the parameter shown, or validates it, at its release. A
//           second push within DOUBLE_PUSH_MS of that release leaves the mode, like a push of the encoder. Held in the
//           navigation: see pollResetHold().
void UserInput::pollSelectButton(UserInputHost &host) {
  const uint32_t now = millis();
  const ButtonEvent event = selectButton_.update(now);
  if (event == BUTTON_NONE) {
    return;
  }

  if (event == BUTTON_PUSH) {
    const bool second = selectClicked_ && (uint32_t)(now - selectReleasedAt_) < DOUBLE_PUSH_MS;
    selectClicked_ = false;
    selectHold_ = SELECT_NOTHING;
    send(host, USER_BUTTON, now);   // any action but a turn at rest brings the usual screen back
    if (host.inStandby()) {
      send(host, USER_WAKE, now);   // the first action only wakes the machine
    } else if (settingsMode_) {
      if (second) {
        send(host, USER_SETTINGS_LEAVE, now);   // double push: out of the mode at once, nothing else (no flush)
      } else {
        selectHold_ = SELECT_SETTINGS;
        selectPushedAt_ = now;
      }
    } else if (second && host.flushRunning()) {
      send(host, USER_SELECT_WARM, now);
    } else {
      const bool wasActive = host.extractionActive();
      send(host, USER_SELECT_SHORT, now);
      if (!wasActive) {
        // Nothing ran before the push: a flush may have started. Armed without asking the machine again (it may answer from the
        // state of the pass before). The long push and the second push ask flushRunning() themselves, later: a refused flush
        // (no water, calibration...) gives no warm up there.
        selectHold_ = SELECT_FLUSH;
      }
    }
  } else if (event == BUTTON_LONG) {
    if (selectHold_ == SELECT_FLUSH && host.flushRunning()) {   // (not if the start button stopped it meanwhile)
      selectHold_ = SELECT_NOTHING;
      send(host, USER_SELECT_WARM, now);
    }
  } else if (selectHold_ == SELECT_SETTINGS) {   // the release of a short push in the settings mode
    selectHold_ = SELECT_NOTHING;
    if (resetPart_ > 0) {
      send(host, USER_ACTIVITY, now);   // the hold was given up: neither the defaults nor an edit
    } else if (settingsMode_) {
      send(host, USER_SELECT_SHORT, now);
      selectClicked_ = true;   // a second push may follow
      selectReleasedAt_ = now;
    } else {
      send(host, USER_ACTIVITY, now);   // the mode was left meanwhile: the release still counts as an action
    }
  } else if (selectHold_ == SELECT_FLUSH) {      // the release of the push that started a flush: a second push may follow
    selectHold_ = SELECT_NOTHING;
    selectClicked_ = true;
    selectReleasedAt_ = now;
  }
}

// The select button held in the navigation of the settings mode. Whatever ends the mode (start button, steam switch) ends it too.
void UserInput::pollResetHold(UserInputHost &host) {
  resetPart_ = 0;
  if (selectHold_ != SELECT_SETTINGS || !settingsMode_ || settingsEditing_) {
    return;
  }

  const uint32_t now = millis();
  const uint32_t held = now - selectPushedAt_;
  if (held >= SETTINGS_RESET_HOLD_MS) {
    selectHold_ = SELECT_NOTHING;   // its release does nothing
    send(host, USER_SETTINGS_RESET, now);
  } else if (held >= SETTINGS_RESET_ARC_AFTER_MS) {
    resetPart_ = 1 + (held - SETTINGS_RESET_ARC_AFTER_MS) * (SETTINGS_GAUGE_FULL - 1) / (SETTINGS_RESET_HOLD_MS - SETTINGS_RESET_ARC_AFTER_MS);
  }
}

// The start / stop button (see PushButton.h): the action is taken at the push (not at the release). Like any action it wakes the
// machine up, and that first action is not handled.
void UserInput::pollStartButton(UserInputHost &host) {
  const uint32_t now = millis();
  if (startButton_.update(now) != BUTTON_PUSH) {
    return;   // a push held longer does nothing more
  }
  startPushed(host, now);
}

void UserInput::startPushed(UserInputHost &host, uint32_t now) {
  send(host, USER_BUTTON, now);   // any action but a turn at rest brings the usual screen back
  send(host, host.inStandby() ? USER_WAKE : USER_START, now);
}

// A move of the steam switch (not its position at power-up): closed asks for the steaming mode, open leaves it.
void UserInput::pollSteamSwitch(UserInputHost &host) {
  const uint32_t now = millis();
  const SwitchEvent event = steamSwitch_.update(now);
  if (event == SWITCH_NONE) {
    return;
  }
  send(host, event == SWITCH_CLOSED ? USER_STEAM_ON : USER_STEAM_OFF, now);
}

// A push of the select button made from the console: a flush or a warm up at once, without the wait of a hold nor a second push to come. In
// the settings mode the short one starts or validates the edit, as the release of the button does; the long one means nothing there.
void UserInput::selectPushed(UserInputHost &host, UserEventType event) {
  const uint32_t now = millis();
  selectClicked_ = false;         // a push of the hand before this one must not pair with the next one...
  selectHold_ = SELECT_NOTHING;   // ...nor a button still held turn this flush into a warm up
  send(host, USER_BUTTON, now);
  send(host, host.inStandby() ? USER_WAKE : event, now);
}

// The gesture of the console: the same events as those of the hand, by the same functions
void UserInput::pollRemote(UserInputHost &host) {
  const RemoteGesture gesture = remote_;
  if (gesture == REMOTE_TURN) {
    const int8_t step = remoteSteps_ > 0 ? 1 : -1;
    remoteSteps_ = host.inStandby() ? 0 : remoteSteps_ - step;   // the first action only wakes: the rest of the turn is dropped with it
    if (remoteSteps_ == 0) {
      remote_ = REMOTE_NONE;
    }
    encoderMoved(host, step < 0, step > 0, PUSH_NONE);
    return;
  }

  remote_ = REMOTE_NONE;
  switch (gesture) {
    case REMOTE_START:     startPushed(host, millis());                      break;
    case REMOTE_STOP:      send(host, USER_STOP, millis());                  break;
    case REMOTE_FLUSH:     selectPushed(host, USER_SELECT_SHORT);            break;
    case REMOTE_WARM:      selectPushed(host, USER_SELECT_WARM);             break;
    case REMOTE_DEFAULTS:  selectPushed(host, settingsMode_ && !settingsEditing_ ? USER_SETTINGS_RESET : USER_ACTIVITY); break;
    case REMOTE_PUSH:      encoderMoved(host, 0, 0, PUSH_SHORT);             break;
    case REMOTE_LONG:      encoderMoved(host, 0, 0, PUSH_LONG);              break;
    case REMOTE_STEAM_ON:  send(host, USER_STEAM_ON, millis());              break;
    case REMOTE_STEAM_OFF: send(host, USER_STEAM_OFF, millis());             break;
    default:               break;   // no gesture waits
  }
}
