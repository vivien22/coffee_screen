// ScreenControllerTestAccess: what the host tests reach inside ScreenController (its `friend struct`), one function per thing, each
// saying why the public interface is not enough. The tests do not call it in their bodies: they call the helpers under it, which
// decide how a value is read.
//
// Why the screen needs one at all: its interface is made of orders (show...()) and gives nothing back but the pixels. The tests of the
// screen alone read the pixels of the stub; what is here is what the pixels do not say.

#pragma once
#include "src/user/display/ScreenController.h"

// The ring of the screen (display/ProgressRing.h): what it was told and what it holds. It publishes nothing: the screen only gives it orders.
struct ProgressRingTestAccess {
  static uint8_t arcTarget(const ProgressRing &ring) { return ring.arcTarget_; }
  static uint8_t arcShown(const ProgressRing &ring) { return ring.arcShown_; }
  static bool holdArc(const ProgressRing &ring) { return ring.holdArc_; }
  static uint8_t gaugeSlices(const ProgressRing &ring) { return ring.gauge_.slices; }   // segments of the gauge (settings mode), its glide included
  static ArcLook look(const ProgressRing &ring, uint8_t slice) { return ring.shown_[slice]; }   // what a slice is on the screen
};

struct ScreenControllerTestAccess {
  // The fade of the backlight (its phase, its level). The pin only has the duty cycle, which is the square of the level (0 a little
  // before the level is) and says nothing of the phase: "rising again" and "steady" cannot be told apart at one moment.
  static const BacklightFade &backlight(const ScreenController &screen) { return screen.backlight_; }

  // The whole screen drawn again as the state says, at once and without the fade of the backlight that changeScreen() puts around it:
  // the reference of the property "what was drawn step by step is what a fresh drawing gives".
  static void drawNewScreen(ScreenController &screen) { screen.drawNewScreen(); }

  // The picture of the standby is what the screen holds (nothing else is drawn meanwhile). The pixels say it only where the real
  // drawing functions are linked, and a standby left before the picture was drawn leaves no pixel to look at.
  static bool standbyPictureShown(const ScreenController &screen) { return screen.standbyShown_; }

  // The size the duration is drawn with while `active` is selected: the decision, before any frame of the fade that follows it
  static TextSize durationSize(const ScreenController &screen, ActiveParameter active) { return screen.durationSize(active); }

  // ----- What the screen was told and holds, for the tests of the machine as a whole (test_machine.cpp). Its drawing functions are
  // replaced there by a log of the calls: a call says what was drawn at one moment, not what the screen holds now, and nothing is
  // logged for the ring.
  static uint8_t arcTarget(const ScreenController &screen) { return ProgressRingTestAccess::arcTarget(screen.ring_); }   // segments of the ring wanted
  static uint8_t arcShown(const ScreenController &screen) { return ProgressRingTestAccess::arcShown(screen.ring_); }     // segments drawn
  static bool holdArc(const ScreenController &screen) { return ProgressRingTestAccess::holdArc(screen.ring_); }          // the ring shows the hold of the encoder
  static ArcLook ringLook(const ScreenController &screen, uint8_t slice) { return ProgressRingTestAccess::look(screen.ring_, slice); }
  static int16_t volumeShown(const ScreenController &screen) { return screen.volumeShown_; }
  static bool volumeInTenths(const ScreenController &screen) { return screen.volumeInTenths_; }   // volumeShown is in tenths: what was counted
  static int16_t durationShown(const ScreenController &screen) { return screen.durationShown_; }
  static PhaseTag durationTagShown(const ScreenController &screen) { return screen.durationTagShown_; }
  static PhaseTag volumeTag(const ScreenController &screen) { return screen.volumeContent(0).tag; }   // the tag of the volume field as it is drawn
  static int16_t volumeField(const ScreenController &screen, int16_t volume) { return screen.volumeContent(volume).number; }   // its number
  static bool weightShown(const ScreenController &screen) { return screen.weightTenths_ != ScreenController::NO_WEIGHT && screen.volumeTagShown_ == PHASE_TAG_NONE; }
  static int16_t weightTenths(const ScreenController &screen) { return screen.weightTenths_; }
  static int8_t battery(const ScreenController &screen) { return screen.battery_; }
  static bool volumeInGrams(const ScreenController &screen) { return screen.volumeInGrams_; }
  static bool settingsMode(const ScreenController &screen) { return screen.settingsMode_; }
  static bool screenOff(const ScreenController &screen) { return screen.screenOff_; }       // the backlight is held off (long standby)
  static bool tagBlinking(const ScreenController &screen) { return screen.tagBlink_.blinking(); }     // FLUSH / WARM
  static bool tagVisible(const ScreenController &screen) { return screen.tagBlink_.visible(); }
  static bool dropBlinking(const ScreenController &screen) { return screen.dropBlink_.blinking(); }   // no water
};

// ----- The helpers of the tests -----
static inline const BacklightFade &backlightOf(const ScreenController &screen) { return ScreenControllerTestAccess::backlight(screen); }
static inline void drawNewScreen(ScreenController &screen) { ScreenControllerTestAccess::drawNewScreen(screen); }
static inline bool standbyPictureShown(const ScreenController &screen) { return ScreenControllerTestAccess::standbyPictureShown(screen); }
static inline TextSize durationSizeFor(const ScreenController &screen, ActiveParameter active) {
  return ScreenControllerTestAccess::durationSize(screen, active);
}
// What the screen holds (test_machine.cpp)
static inline uint8_t arcWanted(const ScreenController &screen) { return ScreenControllerTestAccess::arcTarget(screen); }
static inline uint8_t arcDrawn(const ScreenController &screen) { return ScreenControllerTestAccess::arcShown(screen); }
static inline bool holdArcShown(const ScreenController &screen) { return ScreenControllerTestAccess::holdArc(screen); }
static inline ArcLook ringLook(const ScreenController &screen, uint8_t slice) { return ScreenControllerTestAccess::ringLook(screen, slice); }
static inline int16_t volumeShown(const ScreenController &screen) { return ScreenControllerTestAccess::volumeShown(screen); }
static inline int16_t durationShown(const ScreenController &screen) { return ScreenControllerTestAccess::durationShown(screen); }
static inline PhaseTag durationTagShown(const ScreenController &screen) { return ScreenControllerTestAccess::durationTagShown(screen); }
static inline PhaseTag volumeTagShown(const ScreenController &screen) { return ScreenControllerTestAccess::volumeTag(screen); }
static inline int16_t volumeFieldShown(const ScreenController &screen, int16_t volume) { return ScreenControllerTestAccess::volumeField(screen, volume); }
static inline bool volumeInTenths(const ScreenController &screen) { return ScreenControllerTestAccess::volumeInTenths(screen); }
static inline bool weightShown(const ScreenController &screen) { return ScreenControllerTestAccess::weightShown(screen); }
static inline int16_t weightTenthsShown(const ScreenController &screen) { return ScreenControllerTestAccess::weightTenths(screen); }
static inline int8_t scaleBatteryShown(const ScreenController &screen) { return ScreenControllerTestAccess::battery(screen); }
static inline bool volumeInGrams(const ScreenController &screen) { return ScreenControllerTestAccess::volumeInGrams(screen); }
static inline bool settingsModeOn(const ScreenController &screen) { return ScreenControllerTestAccess::settingsMode(screen); }
static inline bool backlightHeldOff(const ScreenController &screen) { return ScreenControllerTestAccess::screenOff(screen); }
static inline bool tagBlinking(const ScreenController &screen) { return ScreenControllerTestAccess::tagBlinking(screen); }
static inline bool tagVisible(const ScreenController &screen) { return ScreenControllerTestAccess::tagVisible(screen); }
static inline bool dropBlinking(const ScreenController &screen) { return ScreenControllerTestAccess::dropBlinking(screen); }
