/*
  display: drawing of the coffee screen on the GC9A01 round display (240 x 240).

  It only draws what it is given: the three values shown on the screen
  (temperature in degrees C, volume in ml, duration in s) and the heater indicator.
  It knows nothing about the machine; what to show and when is decided by ScreenController.

  Positions, colors and icon data are in Layout.h, the fonts are in Fonts.h
  (both are only used by Display.cpp), the pins are in Config.h.

  Requires the Adafruit GFX Library and Adafruit GC9A01A.
*/

#pragma once

#include <Arduino.h>
#include <Adafruit_GFX.h>
#include <Adafruit_GC9A01A.h>
#include "../../common/config/Config.h"
#include "../../common/model/PressureCurve.h"

// The progress of the rolling digits of drawVolume() and drawDuration(): 0 to 254 draws a frame of the roll from the number drawn last
// to the new one, DISPLAY_ROLL_DONE draws the new number as it is (see drawNumber in Display.cpp).
#define DISPLAY_ROLL_DONE 255

// The brightness of the texts drawn from now on (0 to 255, 255 = their color): the colors of the text are blended with COLOR_BG. The icons
// are not texts. Set it back to 255 after a faded drawing (see ScreenController, change of parameter).
void setTextBrightness(uint8_t level);

// The next drawing of a number field (0 = temperature, 1 = volume, 2 = duration) is complete: its zone, its number, its unit and its tag are drawn,
// even if the field already shows the same look. Used by the faded rows: what is on the screen is at another brightness.
void forgetField(uint8_t field);

// The same, but the zone is not erased first: the number, the unit and the tag are drawn over what is there (the frames of a fade at
// another brightness, where an erase followed by a drawing would make the unit and the tag blink).
void repaintField(uint8_t field);

// Size of the digits of a value
enum TextSize {
  TEXT_SIZE_SMALL,
  TEXT_SIZE_LARGE
};

// Phase tag drawn in the volume field ("PRE": the volume then counts down the millilitres left
// to send) or in the duration field ("WAIT", "FLUSH": the duration then counts down the seconds
// left in the phase).
enum PhaseTag : uint8_t {
  PHASE_TAG_NONE,              // nothing: normal extraction or no extraction
  PHASE_TAG_PREINFUSION,       // "PRE":  the puck is being wetted (volume field)
  PHASE_TAG_PREINFUSION_WAIT,  // "WAIT": the puck is soaking (duration field)
  PHASE_TAG_FLUSH,             // "FLUSH": the grouphead is rinsed, or waits to be (duration field)
  PHASE_TAG_CALIBRATION        // "CAL": the weight of the cup is entered (volume field)
  , PHASE_TAG_LIMIT              // "LIMIT": the flow limit of the extraction (volume field, test)
  , PHASE_TAG_WARM               // "WARM": the warm up volume is set (volume field), or the warm up runs (duration field)
  , PHASE_TAG_GRAMS              // no tag, but the unit is "g" instead of "ml": the extraction is weighed by the scale (volume field)
  , PHASE_TAG_WEIGHT             // the same for a measured weight: the value is in TENTHS of g (an int16_t, can be negative), "36.4 g" 
  , PHASE_TAG_TENTHS             // the same for a volume counted in ml: the value is in TENTHS of ml, "36.5 ml" (what an extraction has counted)
  , PHASE_TAG_BATTERY            // no tag, the unit is "%": the battery of the scale (volume field)
  , PHASE_TAG_ERROR              // never given: what the temperature field remembers while it holds "ERR" (drawTemperatureError())
  , PHASE_TAG_PREINFUSION_TENTHS // "PRE" while the water runs: the value is in TENTHS of ml, drawn as PHASE_TAG_TENTHS ("7.3 ml"). The setting is
                                 // a whole number (PHASE_TAG_PREINFUSION)
  , PHASE_TAG_STEPS              // no tag, the counter of a utility holds its steps, "0/5" (drawSteps()). The next three: the same...
  , PHASE_TAG_STEPS_PUMP         // ...with "PUMP": the pump pushes
  , PHASE_TAG_STEPS_WAIT         // ...with "WAIT": the pause after a step
  , PHASE_TAG_STEPS_PAUSE        // ...with "PAUSE": the programme stopped by the start button
  , PHASE_TAG_TIME               // "TIME": the coffee of the result was ended by the duration of its last phase (duration field)
  , PHASE_TAG_WATER_PUMP         // "PUMP" and "PAUSE" with the water left of a phase of a utility (duration field, drawn with drawUtilityWater())
  , PHASE_TAG_WATER_PAUSE
};

// Initialize the screen and fill it with the background color.
// The backlight stays off, to avoid artefacts at power-on and so that the first drawing (icons, values) is not
// seen piece by piece: call showDisplay() once everything is drawn.
void beginDisplay();

// Switch the backlight on: the screen appears complete.
void showDisplay();

// The brightness of the backlight, 0 (off) to 255, as the eye should see it: the duty cycle of the PWM is the square of it (perceptual curve).
// The pin is only driven with analogWrite(): nothing else writes to it.
void setBacklight(uint8_t level);

// The welcome picture of the start-up: beginWelcome() draws it (right after beginDisplay()) and switches the backlight
// on; it stays until endWelcome() (the caller waits WELCOME_MS between the two, and starts what has to be done in the
// meantime), which switches the backlight off and clears the picture.
void beginWelcome();
void endWelcome();

// The standby: the welcome picture replaces the whole screen (the screen is cleared and the picture drawn; the backlight is not touched: the
// caller switches it off before and on after). The caller then draws the real screen again in full (clearScreen() first).
void showStandbyPicture();

// Draw the fixed icons, thermometer and clock (the drop: drawDrop()). utility: those of the layout of a utility, which has no temperature
// (UTILITY_* in Layout.h)
void drawIcons(bool utility = false);
void drawThermometer();   // the first one alone

// Show or hide the drop icon alone: at start-up, when the screen is drawn again and for the blinking after a no-flow error.
// inside: nothing (value not used), the level of the tank as a number (value: %), or as water (value: rows, dropWaterRows()).
enum DropInside : uint8_t { DROP_EMPTY, DROP_NUMBER, DROP_WATER };
// utility: its place in the layout of a utility
void drawDrop(bool visible, DropInside inside, uint8_t value, bool utility = false);
// The rows of water of a level (%): the drop is worth drawing again only when they change
uint8_t dropWaterRows(uint8_t percent);

// The short name of the profile in use, small and dim, centred at the top of the main screen. Nothing else is drawn on its rows
// but the lines of a past coffee; erase: it takes their place. alert: in the orange of the tags, for what the user has to do.
void drawTopName(const char *name, bool erase = false, bool alert = false);

// The word beside the scale of a coffee (SCALE_* in Layout.h): what it says and its place, beside the part that is lit. Drawn over what is there, at
// the brightness of setTextBrightness(); visible false: its place is erased.
enum ScaleWord : uint8_t { WORD_NONE, WORD_SLOW, WORD_NORMAL, WORD_FAST, WORD_SLOW_LOW_PRESSURE, WORD_LOW_PRESSURE };
void drawScaleWord(ScaleWord word, bool visible);

// The progress arc: a ring of ARC_SEGMENTS segments along the edge of the screen, clockwise from 12 o'clock, in the icon color
// with smooth edges. drawArc() gives each segment its look, whatever it had before; the whole ring in one go costs about 30 ms. eraseArc()
// clears the ring (it is quick to compute: a few rows of pixels). prepareArc(): once at start-up, the geometry (slow).
enum ArcLook : uint8_t {
  ARC_OFF,     // the background: nothing is seen
  ARC_FAINT,   // the look of the whole circle under the arc (ARC_TRACK_PERCENT)
  ARC_LIT,     // the color of the icons
  ARC_FADING,  // between the two: the brightness given to drawArc()
  ARC_GOING,   // between the background and ARC_LIT: the same brightness (the ring of a mode that is left)
  ARC_KEEP     // (for drawArc(): the segment is not drawn, it stays as it is)
};
// The dot at the tip of the arc (ARC_DOT_SIZE): its place is a number of segments from 12 o'clock, 1 to ARC_SEGMENTS
const uint8_t ARC_NO_DOT = 0xFF;
// Whether a dot there has pixels in that segment: those segments are to be drawn again when the dot moves
bool arcDotCovers(uint8_t dot, uint8_t segment);
// looks: ARC_SEGMENTS of them; fading: 0 (as ARC_FAINT, or ARC_OFF for ARC_GOING) to 255 (as ARC_LIT); dot: where it is, drawn over the segments that are drawn
void drawArc(const ArcLook *looks, uint8_t fading = 0, uint8_t dot = ARC_NO_DOT);
void eraseArc();
void prepareArc();

// Steaming mode: the screen is cleared (everything gone, the fields are drawn again in full afterwards), then only the
// temperature is drawn, in large digits in the middle of the screen. error: "ERR" instead (probe fault).
void clearScreen();
// The decoration of the steaming screen: the thermometer left of the temperature, volutes above it.
void drawSteamIcon();
void drawSteamTemperature(double value, bool error);

// Draw one value: its zone is erased, then the value and its unit are drawn
void drawTemperature(double value, TextSize size);
// Temperature sensor fault: "ERR" replaces the value and its unit. Nothing is drawn when the field holds it already.
void drawTemperatureError();
// tag: top right of the field, above the unit (PHASE_TAG_PREINFUSION in the volume field).
// redrawTag false: only the number and its unit are erased and redrawn, the tag already on the
// screen is left as it is (use it when only the number changed). true: the whole field is redrawn.
// PHASE_TAG_PREINFUSION_TENTHS is the exception: right-aligned on the "ml", it moves with it, whatever redrawTag says.
// The flow limit of the extraction, tenths of ml/s shown as "2:5 ml/s" in the volume field, with the tag LIMIT
void drawFlowLimit(uint16_t tenths, bool redrawTag);
void drawPressureLimit(uint16_t bar, bool redrawTag);   // the pressure a profile holds: "6 bar", with the tag LIMIT too
// progress: DISPLAY_ROLL_DONE, or a frame of the roll from the number drawn last (the digits that change leave upward, the new ones come
// from below); only when the field shows the same look (size, tag) as before.
void drawVolume(uint16_t value, TextSize size, PhaseTag tag, bool redrawTag, uint8_t progress = DISPLAY_ROLL_DONE);
// The layout of a utility (UTILITY_* in Layout.h), all in large digits, over a screen cleared of the other one. Its first row is the volume
// field: the steps, "3/5" (a digit each), tag: one of the PHASE_TAG_STEPS, or the water of a flush in whole ml. Its tag, between the two
// rows, belongs to the first one. redrawTag as drawVolume(); another count needs it too. The second row, the duration field, has no tag.
void drawSteps(uint8_t step, uint8_t count, PhaseTag tag, bool redrawTag);
void drawUtilityWater(uint16_t ml, PhaseTag tag, bool redrawTag, uint8_t progress = DISPLAY_ROLL_DONE);
void drawUtilityTime(uint16_t seconds, uint8_t progress = DISPLAY_ROLL_DONE);
void drawUtilityTag(PhaseTag tag, bool visible);   // the tag alone, as drawPhaseTag()
// The setting of the pre-infusion in the volume field, with the tag PRE: "Off" (0), "Auto" (PREINFUSION_AUTO), else the volume in
// large digits as drawVolume(). redrawTag as drawVolume().
void drawPreinfusionSetting(uint16_t value, bool redrawTag);
// The profile screen (see PROFILE_* in Layout.h), over a cleared screen: "PROFILE", then the name and the dots
void drawProfileTitle();
// The short name of a profile in the middle of the profile screen (letters, digits, spaces, '/'), at the brightness of setTextBrightness
// (the frames of the fade of a change of name are drawn over the previous one); erase: its zone is cleared first (a new name)
void drawProfileName(const char *name, bool erase);
// The dots under the name: one per profile, the chosen one (index) orange and larger
void drawProfileDots(uint8_t index, uint8_t count);
// The number of the profile (its place in the menu from 1), centred on x under the chosen dot; progress < 255: a frame of the horizontal roll from
// previous (direction 1 = the numbers move to the left)
void drawProfileNumber(int16_t x, uint8_t number, uint8_t previous, int8_t direction, uint8_t progress);
// The width (px) a short name takes (its advances)
int16_t profileNameWidth(const char *name);
// tag: top right of the field, above the unit, whatever the size of the digits.
// redrawTag false: only the number and its unit are erased and redrawn, the tag already on the
// screen is left as it is (use it when only the number changed). true: the whole field is redrawn.
void drawDuration(uint16_t value, TextSize size, PhaseTag tag, bool redrawTag, uint8_t progress = DISPLAY_ROLL_DONE);

// Show or hide the phase tag of the duration field alone (blinking tag): drawn again at its
// place, or erased.
void drawPhaseTag(PhaseTag tag, bool visible);

// ----- The pressure transducer -----
// The place of the temperature row, back after a graph: erased, with the thermometer drawn again (the temperature is drawn again by
// drawTemperature(), its field forgotten).
void drawTemperatureTop();
// The top of the screen while an extraction draws its graph in live: the place of the graph and of the name of the profile erased, then one row
// over the graph, the pressure ("9.2 bar") and the temperature in whole degrees, dim ("92 C"); "--" for a fault of either.
void drawLiveTop();
void drawLivePressure(float bar, bool valid);
void drawLiveTemperature(double celsius, bool error);
void eraseLiveRow();   // the row alone: the graph under it stays
// The graph of the pressure of an extraction (GRAPH_* in Layout.h), in one go: a line through its samples, softened on its edges, over
// the dotted line of 9 bar, over the grey area of its setpoint (filled down to 0 bar; none where it is 0). While the curve has
// fewer samples than its total, the rest stays empty on the right. Nothing is drawn beyond CONTENT_RADIUS. eraseAround: what the top of the screen held around it is erased first (not over another graph).
// drawn: the screen already shows that many samples of this very curve, in the same width: only the columns that the next ones change are
// drawn, and the result is the graph drawn in one go. 0: the whole graph.
// Such a curve, whose end is still to come, has a dot on its last sample (GRAPH_DOT_SIZE): it moves with it, and the last sample takes it away.
void drawPressureGraph(const PressureCurve &curve, bool eraseAround, uint16_t drawn = 0);
// Some columns of the whole graph, from 'first' up to 'end' (not included): the whole graph in several goes gives the same picture. The
// rows under 0 bar are drawn too, whatever dot was there.
void drawPressureGraphColumns(const PressureCurve &curve, int16_t first, int16_t end);
// The dotted line of 9 bar alone, over an erased place: the frame of a graph in live that has no curve yet.
void drawPressureGraphFrame();
// The part of that dot that may be under the graph: to erase before ANOTHER graph (or the same in another width) is drawn over it.
void eraseUnderGraph();
// The two lines over the graph of a past coffee, small and dim: its number in the journal ("#245"), the short name of the profile it ran
// (nullptr: not known, no second line). They replace those of another coffee, or the name of the profile
// in use; drawTopName() takes their place, after drawTemperatureTop() has erased the graph.
void drawPastCoffeeLines(uint8_t number, const char *profile);
// The pressure of the steaming screen and of its cooldown, centered under the temperature
void drawSteamPressure(float bar, bool valid);

// Dot next to the temperature, visible while the heater is on
void drawHeaterIndicator(bool visible, bool steaming = false);   // steaming: the place of the steaming screen
