// ScreenControllerTestAccess: what the host tests reach inside ScreenController (its `friend struct`), one function per thing, each
// saying why the public interface is not enough. The tests do not call it in their bodies: they call the helpers under it, which
// decide how a value is read.
//
// Why the screen needs one at all: its interface is made of orders (show...()) and gives nothing back but the pixels. The tests of the
// screen alone read the pixels of the stub; what is here is what the pixels do not say.

#pragma once
#include "src/display/ScreenController.h"

struct ScreenControllerTestAccess {
  // The fade of the backlight (its phase, its level). The pin only has the duty cycle, which is the square of the level (0 a little
  // before the level is) and says nothing of the phase: "rising again" and "steady" cannot be told apart at one moment.
  static const BacklightFade &backlight(const ScreenController &screen) { return screen.backlight_; }

  // The whole screen drawn again as the state says, at once and without the fade of the backlight that changeScreen() puts around it:
  // the reference of the property "what was drawn step by step is what a fresh drawing gives".
  static void drawNewScreen(ScreenController &screen) { screen.drawNewScreen(); }

#if WELCOME_MS > 0
  // The picture of the standby is what the screen holds (nothing else is drawn meanwhile). The pixels say it only where the real
  // drawing functions are linked, and a standby left before the picture was drawn leaves no pixel to look at.
  static bool standbyPictureShown(const ScreenController &screen) { return screen.standbyShown_; }
#endif

  // The size the duration is drawn with while `active` is selected: the decision, before any frame of the fade that follows it
  static TextSize durationSize(const ScreenController &screen, ActiveParameter active) { return screen.durationSize(active); }
};

// ----- The helpers of the tests -----
static inline const BacklightFade &backlightOf(const ScreenController &screen) { return ScreenControllerTestAccess::backlight(screen); }
static inline void drawNewScreen(ScreenController &screen) { ScreenControllerTestAccess::drawNewScreen(screen); }
#if WELCOME_MS > 0
static inline bool standbyPictureShown(const ScreenController &screen) { return ScreenControllerTestAccess::standbyPictureShown(screen); }
#endif
static inline TextSize durationSizeFor(const ScreenController &screen, ActiveParameter active) {
  return ScreenControllerTestAccess::durationSize(screen, active);
}
