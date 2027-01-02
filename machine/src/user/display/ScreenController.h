/*
  ScreenController: what the screen shows and when it is redrawn.

  It holds the value currently shown in each field and the parameter drawn large; fields are redrawn only when marked dirty.
  The settings being edited and the parameter selected are NOT its own: they are in the ParameterEditor of the machine, which it
  only reads, through a DraftView (begin()). Whoever changes the editor (ui/UserInterface, ui/ParameterPanel) tells the screen afterwards what changed
  (showSelection(), parameterAdjusted(), profileChosen(), settingsReplaced()...), so that it can fade or roll the rows.
  With ProfileScreen, ProgressRing and PressureGraph, the only modules that call Display.h; it knows nothing about the sensors or the heater,
  which are pushed to it through the show...() methods.
*/

#pragma once
#include <Arduino.h>
#include "../../common/model/Settings.h"
#include "Display.h"           // PhaseTag
#include "DraftView.h"         // ActiveParameter, the settings being edited (read only)
#include "Blinker.h"
#include "DigitRoll.h"
#include "BacklightFade.h"
#include "ProfileScreen.h"
#include "ProgressRing.h"
#include "PressureGraph.h"
#include "../../common/config/Config.h"


class ScreenController {
  public:
    // Initialize the display and show the welcome picture (the backlight goes on). The real screen is not drawn yet:
    // do what has to be done at start-up (it takes place while the picture is shown), then finishWelcome(),
    // update() and show().
    // draft: the settings being edited, owned by the machine and already begun; the screen keeps a reference and only reads it.
    // dark: nothing is shown, the backlight stays off (the machine is switched off: show() is not called either).
    void begin(const DraftView &draft, bool dark = false);

    // Waits until the welcome picture has been shown WELCOME_MS since begin(), clears it in the dark, and draws the
    // icons. Blocks for the rest of that time: call it once, at start-up.
    void finishWelcome();

    // A fade (of a row, or of the backlight at a big change of the screen) or a roll of digits is in progress or about to start: the machine does not write the data flash meanwhile (a block
    // operation takes the loop for some milliseconds, which would be seen as a jerk).
    bool animating() const;

    // Switch the backlight on. Call it once after the first update(): the icons and the values then appear together.
    void show();

    // The standby: the welcome picture replaces the screen (the backlight fades out, the picture is drawn in the dark, the backlight fades in),
    // and nothing else is drawn (update() only runs the fade) until leaveStandby(), which does the same with the real screen, drawn
    // again in full.
    void enterStandby();
    void leaveStandby();
    // A long standby: the backlight goes off and stays off (nothing is drawn) until leaveStandby(). May be called again and again.
    void standbyScreenOff();

    // Call on every loop pass: blinking of the FLUSH / WARM tag and of the drop, redraw of the dirty fields.
    void update(uint32_t now);

    // ----- What the user changed (the change is already made in the editor; see ui/ParameterPanel) -----
    // The parameter selected in the editor is drawn now (animate: the rows fade, see FADE_OUT_MS). A navigation not drawn yet is
    // drawn first: call settleNavigation() BEFORE changing the selection of the editor, and this after.
    void showSelection(bool animate = false) { activate(draft_->active(), animate); }

    // Navigation of the settings mode: the selection of the editor moved by a turn (ParameterEditor::moved()). When the turns come
    // fast only the parameter finally reached is drawn, NAVIGATION_SETTLE_MS after the last turn. The row that is left goes back to its
    // normal size at once (no fade out), and only then the row reached fades in. settleNavigation() starts that now (the machine calls it before an edit starts, and before any other change of the selection).
    void selectionMoved();
    void settleNavigation();

    // The progress arc of a held encoder (the machine only calls it when nothing runs): done goes from 0 to 1. When it is
    // over, the ring is emptied (clearHoldArc(), nothing running) or left to what has taken it over (dropHoldArc(), an extraction started).
    void showHoldArc(float done);
    void clearHoldArc();
    void dropHoldArc() { ring_.dropHold(); }

    // The settings of the editor were replaced (from the phone, while nothing runs; the volume is selected and drawn already): the
    // temperature follows the new offset. The caller shows the ready state with them (showReady())
    void settingsReplaced();
    // The profiles are others (the ESP32): the name of the one chosen may have changed without a turn of the encoder
    void profilesReplaced();

    // Steaming mode: the screen shows the temperature alone, in large digits (the rest of the screen is cleared); the encoder sets
    // the steaming temperature (shown STEAM_SETPOINT_SHOW_MS after each turn, then the measured one again). leaveSteaming()
    // draws the real screen again in full, with the volume selected. Both change the screen through the fade of the backlight (see
    // BACKLIGHT_FADE_OUT_MS): the new screen is drawn by update() once the backlight is off.
    // leaveSteaming(true) keeps the steaming screen as it is (the boiler is cooled down, see
    // boiler/BoilerCooldown.h) until endCooldown(), which draws the real screen.
    // The editor selects the temperature before enterSteaming(), and the volume before the real screen comes back (ParameterPanel).
    void enterSteaming();
    void leaveSteaming(bool cooldown = false);
    void endCooldown();
    bool steaming() const { return steaming_; }
    bool coolingDown() const { return cooldown_; }


    // The profile screen (asked by the user 2026-12-06, variant B of the previews): a turn of the encoder to the right at rest fades the whole screen
    // out with the backlight (PROFILE_FADE_OUT_MS), draws "PROFILE", the short name of the profile and its dots in the dark, and fades the
    // backlight in (PROFILE_FADE_IN_MS). That first turn shows the profile in use; the next ones change it: only the dots and the numbers scroll, the name stays and gives way to the new one PROFILE_NAME_DELAY_MS after the last turn. PROFILE_NAME_SHOW_MS
    // after the last turn the usual screen comes back the same way.
    // profileTurn(): a turn at rest; returns the profile it chooses (the caller sets it in the editor, then calls profileChosen()), or
    // NO_PROFILE when it changes none (the first turn, which opens the screen, or a single profile).
    static const int16_t NO_PROFILE = ProfileScreen::NO_PROFILE;
    int16_t profileTurn(int16_t delta);
    void profileChosen();
    bool profileScreen() const { return profileScreen_; }
    // Back to the usual screen now (any other action: a button, the settings mode, an extraction)
    void leaveProfileScreen();

    // A turn sets the selected parameter (ParameterEditor::adjust()): prepareAdjust() before it (a row in a fade shows its final look,
    // the row being set is shown), parameterAdjusted(adjusted) after it when the value changed (its field shows the new value at once).
    void prepareAdjust();
    void parameterAdjusted(ActiveParameter adjusted);
    // All the values of the profile changed in the editor (after prepareAdjust()): the new ones at once, on every row
    void profileReset();


    // ----- Machine state to show -----
    void showLiveTemperature(uint32_t now, double celsius);
    // Temperature sensor fault: "ERR" replaces the live temperature until showLiveTemperature() is
    // called again (the setpoint is still shown while it is edited). Call it on every pass.
    void showTemperatureError();
    void showHeaterState(bool on);
    // The pressure transducer (PRESSURE_SENSOR): present = it is fitted and read. valid false: "--" (fault, not filtered yet).
    // live: what runs draws the graph of its pressure (an extraction, not a flush nor a warm up): the graph, with the pressure and the
    // temperature in one row over it, in place of the temperature row and of the name of the profile (asked by the user 2026-12-26).
    // In the steaming mode and its cooldown the pressure is under the temperature. Everywhere else it is not shown: at rest, during a
    // flush and a warm up (asked by the user 2026-12-26). Call it on every pass; the pressure is drawn again at most every
    // PRESSURE_DISPLAY_MS, only when its text changes.
    // setpoint: bar is not the measure but the setpoint the user is turning. It looks the same (decided by the user 2026-12-26);
    // it is drawn at once, and so is the measure that takes its place back.
    void showPressure(uint32_t now, bool present, bool live, float bar, bool valid, bool setpoint = false);

    // The settings mode (a navigation and an edit, which look the same but for the ring): the ring is the one of the mode and "Time" shows
    // its duration large. Call it on every pass.
    void setSettingsMode(bool on);
    // What the ring shows in the mode, one or the other on every pass (see ProgressRing). The navigation: "count" parameters, the one
    // reached at "place" (from 0). The edit: where the value is between its limits, a part of SETTINGS_GAUGE_FULL. The gauge glides.
    void showSettingsParts(uint8_t count, uint8_t place) { ring_.showParts(count, place); }
    void showSettingsGauge(uint16_t part, bool glide = true) { ring_.showGauge(part, glide); }
    bool live() const { return live_; }   // read by the tests only
    void showExtractionStarted(bool keepArc = false);   // keepArc: a warm up that goes on from a flush
    // What an extraction, a wait or a warm up has counted is in tenths, "36.5 ml" (or "36.4 g", see showVolumeInGrams()); its final value too
    // endedOnTime: the final values of a coffee that the duration of its last phase ended, with the tag "TIME" over the seconds
    void showExtractionProgress(uint16_t volumeTenths, uint16_t durationSeconds, bool endedOnTime = false);
    // The same tag alone, over the values of a result or of a past coffee: call it on every pass, it only acts when it changes
    void showEndedOnTime(bool on);

    // The progress arc around the screen, of a coffee: one circle, filled by one of these on every pass (ScreenFeed says which). It goes on
    // from one to the other, never back (ProgressRing::fill()); it stays as it is after the last call and goes with clearArc(), showReady() or
    // the next extraction. Not in MANUAL, which has no target.
    // The water that went through the machine (In - Out): the circle is full at the target volume plus the loss (the cup holds In - Out - loss).
    // It moves from the first millilitre, while the cup is still empty, and stands still while no water flows.
    void showWaterSent(float netMl, float lossMl = -1.0f);   // lossMl < 0: the one of the settings
    // The weight in the cup, tenths of g: full at the target
    void showCupWeight(uint16_t tenths);
    // The pump has stopped on the target: the circle closes with the time, full at totalMs
    void closeArc(uint32_t elapsedMs, uint32_t totalMs) { ring_.fill(ProgressRing::BY_TIME, elapsedMs, totalMs); }

    // The arc of a flush or of a warm up: done goes from 0 to 1, call it on every pass.
    void showArcProgress(float done);
    // The arc of a coffee that starts is there at once, empty, without waiting for its first water; none for a profile whose arc never
    // fills ("Manual", no target). dropEmptyArc(): the coffee stopped, a circle that nothing has filled goes.
    void showEmptyArc();
    void dropEmptyArc() { ring_.dropEmpty(); }
    void showStepProgress(float done);   // of a utility: a circle for each phase (ProgressRing::showStep())
    void clearArc() { ring_.clear(); }   // the end of an extraction, a flush or a warm up

    // The graph of the pressure of the extraction that runs (see showPressure(), live) or that has just ended, in place of the temperature
    // row, with the setpoint it followed in grey; awaited: see PressureGraph::show().
    // An empty curve: none, the temperature row comes back (it fades in; the graph itself never fades): what the caller gives while
    // a flush or a warm up runs. While the temperature is selected, on a probe fault ("ERR") and in the steaming mode the row is
    // shown all the same, and the graph is drawn again after it. Call it on every pass: it only draws a change.
    void showPressureGraph(const PressureCurve &curve, bool awaited = false);
    // The scale of the coffee whose result is shown, on the ring, and its word (ProgressRing::showScale()); NONE: none. The word fades in; it fades out
    // with the values, or goes at once (animate false: something starts). Call it on every pass: it only acts on a change. The one of a past coffee comes
    // with it (showPastCoffee()), and showReady() takes it away.
    void showVerdict(const Verdict &verdict, bool animate);

    // How long the graph took to draw since the last call, 0 if it was not drawn (the display does not know the performance trace: the
    // application records it, console command p)
    uint32_t takeGraphMicros() { return graph_.takeDrawMicros(); }
    uint32_t takeRingMicros();   // the same for the ring: all it took since the last call

    // The programme of a utility: the volume field shows its steps, "3/5", with the tag "PUMP" while the pump pushes and "WAIT" in the pause
    // after it ("PAUSE" for both while the start button holds it); the duration counts down the seconds left. At rest the field shows "0/5"
    // (showReady()), and never what the scale says.
    void showSteps(uint8_t step, uint8_t count, bool pumping, bool paused, uint16_t secondsLeft);
    // A phase that ends on its water: the ml left in place of the steps, and the time that has passed
    void showStepWater(uint16_t tenthsLeft, bool paused, uint16_t seconds);

    // Pre-infusion: the volume field counts down the water left to send (tenths of ml), with the "PRE" tag;
    // the duration of the extraction runs as usual.
    void showPreinfusion(uint16_t volumeTenths, uint16_t durationSeconds);

    // Pre-infusion wait: the duration field counts down the seconds left, with the "WAIT" tag.
    void showPreinfusionWait(uint16_t volumeTenths, uint16_t secondsLeft);

    // Ready for the next extraction: the target volume and a duration of 0 s are shown, no tag.
    // In MANUAL mode the volume is 0 (no target).
    void showReady() { showReady(volumeInGrams_, weightTenths_, battery_); }
    // The same, and what else the volume field shows from now on when it is not what is on the screen: the unit of the target, the weight or
    // the battery of the scale in its place (see showWeight(), showScaleBattery()). It changes with the number, in the same fade
    void showReady(bool grams, int16_t weightTenths, int8_t battery);

    // A past coffee, as its result: its volume and its duration; grams: it was weighed; endedOnTime: with the tag "TIME". The rows that change fade; the graph is given
    // by showPressureGraph(), as the one of a result, and has two lines over it: the number of the coffee in the journal and the profile it
    // ran (nullptr: not known). What the scale says now (weight, battery) leaves the volume field: the caller
    // gives none of them while it is shown.
    void showPastCoffee(uint16_t volumeTenths, uint16_t durationSeconds, bool grams, uint8_t number, const char *profile, const Verdict &verdict = Verdict(),
                        bool endedOnTime = false);

    // A flush starts: the ring starts empty. overResult: the volume of the extraction stays on the screen; else the field starts again at 0,
    // at once as for an extraction, and counts the water of the flush.
    void showFlushStarted(bool overResult);

    // Flush: the "FLUSH" tag is shown after the duration. While waiting for the push the duration is
    // the one of the extraction; while flushing it counts down the seconds left in the flush and
    // the tag blinks (flushing = true). volume: the water of the flush, or the result of the extraction it runs over; inTenths: it is given in tenths.
    void showFlush(uint16_t volume, uint16_t secondsLeft, bool flushing, bool inTenths = false);

    // Warm up of the cup: the volume and the duration, the "WARM" tag blinking after the duration.
    void showWarm(uint16_t volumeTenths, uint16_t seconds);

    // No water (an error, or the tank at 0 %): the drop blinks (DROP_BLINK_MS) while true, and is shown again when false.
    // Call it on every pass: it only acts when the value changes.
    void showNoWater(bool none);

    // The level of the tank in %, -1 = not known or no sensor. Inside the drop: nothing, the percentage, or the water that fills it
    // (Settings::waterLook). Call it on every pass: the drop is drawn again only when what it shows changes.
    void showWaterLevel(int8_t percent);

    // The volume of the extraction is a weight (the scale): its unit is "g" instead of "ml" wherever the volume field shows the
    // volume (the target, the cup, the result; not the pre-infusion, the warm up, CAL). Call it on every pass: it only acts when the
    // value changes, and then draws the field again.
    void showVolumeInGrams(bool grams);

    // The weight of the scale in tenths of g (it can be negative) that the volume field shows in place of the volume, NO_WEIGHT =
    // none. A phase that has its tag (PRE) and the settings keep the field. Call it on every pass: it only acts when it changes.
    static const int16_t NO_WEIGHT = -32767 - 1;
    void showWeight(int16_t tenths);

    // The battery of the scale in percent, that the volume field shows in place of the volume or the weight ("80 %"), NO_BATTERY = none
    static const int8_t NO_BATTERY = -1;
    void showScaleBattery(int8_t percent);

    // Why a utility ended, waits or cannot start, or why a profile that needs the pressure, or any one, cannot (the last two), said in place of its name. Call it on every pass: it only acts when
    // it changes.
    enum UtilityAlert : uint8_t { UTILITY_READY, UTILITY_NO_BASKET, UTILITY_NO_SENSOR, UTILITY_OPEN_WAND, UTILITY_LOW_FLOW, UTILITY_FILL_TANK,
                                  UTILITY_CLOSE_WAND,
                                  UTILITY_ERROR,
                                  ANY_PRESSURE_LOST, ANY_BUTTONS_LOST };
    void showUtilityAlert(UtilityAlert alert);

  private:
    friend struct ScreenControllerTestAccess;   // the host tests (test/stubs/ScreenControllerTestAccess.h)

    // What the volume field shows, the first that applies: a number and its tag (which says its unit too) always come together
    struct VolumeContent {
      int16_t number;
      PhaseTag tag;
    };
    VolumeContent volumeContent(int16_t volume) const {
      // Of a utility: its steps, or the water of a phase or of a flush with the tag of what runs, never what the scale says
      if (utilityLayout()) return {volume, stepsShown() ? volumeTagShown_ : durationTagShown_};
      if (volumeTagShown_ != PHASE_TAG_NONE) return {volume, volumeTagShown_};   // a phase keeps the field
      if (battery_ != NO_BATTERY) return {battery_, PHASE_TAG_BATTERY};
      if (weightTenths_ != NO_WEIGHT) return {weightTenths_, PHASE_TAG_WEIGHT};
      if (volumeInTenths_) return {volume, volumeInGrams_ ? PHASE_TAG_WEIGHT : PHASE_TAG_TENTHS};
      return {volume, volumeInGrams_ ? PHASE_TAG_GRAMS : PHASE_TAG_NONE};
    }
    void setVolume(int16_t value, bool inTenths = false, bool ofPastCoffee = false) {
      volumeShown_ = value;
      volumeInTenths_ = inTenths;
      valuesOfPastCoffee_ = ofPastCoffee;
    }

    void setTarget();
    static bool stepsTag(uint8_t tag) { return tag >= PHASE_TAG_STEPS && tag <= PHASE_TAG_STEPS_PAUSE; }
    bool stepsShown() const { return stepsTag(volumeTagShown_); }
    // The unit, the weight or the battery changed: nothing to draw in the layout of a utility, which shows none of them
    void volumeChanged(uint8_t flag) { dirty_ |= utilityLayout() ? DIRTY_NONE : flag; }

    // The main screen has two layouts. The one of a utility (UTILITY_* in Layout.h) has no temperature and nothing at the place it has in the
    // other: the whole screen goes dark between the two (update()). A past coffee has the layout of its own result whatever the profile in use.
    bool utilityLayout() const { return draft_->utility() && !valuesOfPastCoffee_; }
    bool utilityLayoutShown_ = false;   // what is on the screen
    bool layoutChanges() const { return page() == PAGE_MAIN && utilityLayout() != utilityLayoutShown_; }

    enum DirtyFlags : uint16_t {
      DIRTY_NONE        = 0,
      DIRTY_VOLUME      = 1 << 0,   // the whole field: number, unit and tag
      DIRTY_TEMPERATURE = 1 << 1,
      DIRTY_DURATION    = 1 << 2,   // the whole field: number, unit and tag
      DIRTY_HEATER      = 1 << 3,
      DIRTY_DURATION_NUMBER = 1 << 4,   // the number only: the tag already on the screen is kept
      DIRTY_TAG         = 1 << 5,   // the tag of the duration only: it blinks
      DIRTY_VOLUME_NUMBER = 1 << 6,   // the number of the volume only: the tag already on the screen is kept
      DIRTY_PRESSURE    = 1 << 7,   // the pressure over the graph in live, or the one of the steaming screen
      DIRTY_WORD        = 1 << 8,   // the word of the scale of a coffee
      DIRTY_ALL_VALUES  = DIRTY_VOLUME | DIRTY_TEMPERATURE | DIRTY_DURATION
    };

    void render(uint32_t now);
    void drawFixedParts();                      // the icons, the drop, the name of the profile
    void redrawScreen();                        // the real screen (or the steaming one) in full
    void changeScreen(bool fast = false);       // a big change of the screen: the backlight fades out, the new screen is drawn in the dark, the backlight fades in (fast: the profile screen)
    void drawNewScreen();                       // the new screen as the state says (steaming, standby picture, brewing), over a cleared screen
    bool canDraw() const;                       // the screen shows what the state describes: no drawing on a screen about to be replaced
    void activate(ActiveParameter next, bool animate = false);   // select a parameter and show it (animate: the rows fade, see FADE_OUT_MS)
    uint8_t dirtyOfSetting(ActiveParameter parameter) const;   // the part of the screen that shows a parameter being set
    // The tags of the duration field that blink while the water runs
    static bool blinkingTag(uint8_t tag) { return tag == PHASE_TAG_FLUSH || tag == PHASE_TAG_WARM; }
    static const int16_t TARGET = -1;   // for fadeToValues(): not a past coffee
    void fadeToValues(int16_t pastTenths, int16_t duration, bool grams, int16_t weightTenths, int8_t battery, const Verdict &verdict, PhaseTag durationTag);
    void showExtractionValues(uint16_t volumeValue, PhaseTag volumeTag, uint16_t durationValue, PhaseTag durationTag, bool inTenths = true);

    const DraftView *draft_ = nullptr;   // the settings being edited and the parameter selected: the interface's, read only
    const Settings &settings() const { return draft_->settings(); }   // working values (may not be saved)
    // The parameter drawn large. The one selected in the editor while a navigation settles (see selectionMoved()), or just before
    // the screen is told of a change: the fades start from what is drawn.
    ActiveParameter shown_ = PARAMETER_VOLUME;

    // What each field shows
    int16_t volumeShown_ = 0;                       // written by setVolume(), with its unit and whose it is:
    bool volumeInTenths_ = false;                   // a volume counted is in tenths; one that is set (target, setting) is whole
    bool valuesOfPastCoffee_ = false;               // the volume and the duration are those of a past coffee, not of the profile in use
    int16_t durationShown_ = 0;
    PhaseTag volumeTagShown_ = PHASE_TAG_NONE;     // tag drawn in the volume field
    uint8_t stepCount_ = 0;                         // with a tag of the steps: how many there are; volumeShown_ is the one in progress
    bool volumeInGrams_ = false;                    // see showVolumeInGrams()
    int16_t weightTenths_ = NO_WEIGHT;              // see showWeight()
    int8_t battery_ = NO_BATTERY;                   // see showScaleBattery()
    PhaseTag durationTagShown_ = PHASE_TAG_NONE;   // tag drawn in the duration field

    Blinker tagBlink_{FLUSH_BLINK_MS, false};   // the "FLUSH" / "WARM" tag blinks during the flush and the warm up
    DropInside dropInside_ = DROP_EMPTY;        // the level of the tank in the drop, see showWaterLevel()
    uint8_t dropValue_ = 0;
    void drawDropNow();
    Blinker dropBlink_{DROP_BLINK_MS, true};    // the drop icon blinks while there is no water (it disappears at once)
    double temperatureShown_ = 0.0;

    bool steaming_ = false;               // steaming mode: only the temperature is shown
    bool cooldown_ = false;               // the cooldown after it: the same screen
    bool steamScreen() const { return steaming_ || cooldown_; }
    // The page the screen is for, worked out from the modes: the first that applies. The mode under it goes on: steamScreen() stays true
    // under the picture of a standby, and says how the values are to be shown when the page comes back.
    enum Page : uint8_t { PAGE_STANDBY, PAGE_PROFILE, PAGE_STEAMING, PAGE_MAIN };
    Page page() const {
      return standbyShown_ ? PAGE_STANDBY : profileScreen_ ? PAGE_PROFILE : steamScreen() ? PAGE_STEAMING : PAGE_MAIN;
    }
    void showBrewing();
    // The profile screen is shown (or being opened): what it shows and its animations are the ProfileScreen's
    bool profileScreen_ = false;
    ProfileScreen profile_;
    void dropProfileScreen();             // replaced by another screen
    bool steamSetpointShown_ = false;     // steaming: the setpoint is shown (just set), not the measured temperature
    uint32_t steamSetpointUntil_ = 0;
    double liveTemperature_ = 0.0;
    int16_t temperatureKey_ = -1;       // last displayed live temperature (tenths), -1 = none
    bool temperatureError_ = false;     // sensor fault: "ERR" is shown instead of the live temperature
    uint32_t lastTemperatureAt_ = 0;

    bool heaterShown_ = false;
    bool heaterKnown_ = false;

    bool settingsMode_ = false;         // see setSettingsMode()
    // The pressure (see showPressure())
    UtilityAlert utilityAlert_ = UTILITY_READY;   // see showUtilityAlert()
    void drawTop(bool erase) const;     // the name at the top, or what replaces it
    bool live_ = false;                 // an extraction runs, with a transducer: the top of the screen is to be its graph (see topWanted())
    bool pressurePresent_ = false;
    bool setpointShown_ = false;        // the number is the setpoint, not the measure
    float pressureShown_ = 0.0f;
    bool pressureValidShown_ = false;
    int16_t pressureKey_ = -2;          // the text shown: tenths of bar, -1 = "--", -2 = none
    uint32_t lastPressureAt_ = 0;
    static int16_t pressureKeyOf(float bar, bool valid);
    void setLive(bool live);

    PressureGraph graph_;
    bool liveTopDrawn_ = false;   // setLive() has just drawn the top of the graph in live

    // The top of the main screen: ONE place, for one of these at a time. topWanted() says which one it should hold, topShown_ which one its
    // pixels are, showTop() goes from one to the other: a new occupant is a value here and a case in these two.
    // "ERR" is none of them: it is a content of the temperature row, with the same icon and the same dot.
    enum Top : uint8_t {
      TOP_TEMPERATURE,    // the big temperature row, under the name of the profile in use
      TOP_NOTHING,        // the layout of a utility: its rows go up to that name
      TOP_LIVE,           // the graph of the extraction that runs, under one row: the pressure and the temperature replace the name
      TOP_GRAPH,          // the graph of a result, under that name
      TOP_PAST_COFFEE     // the graph of a past coffee, under its two lines: they replace the name
    };
    // A graph that is all the top holds (the live one has values over it and is drawn by parts: it is not one of these)
    static bool isGraph(Top top) { return top == TOP_GRAPH || top == TOP_PAST_COFFEE; }
    static bool holdsGraph(Top top) { return isGraph(top) || top == TOP_LIVE; }   // live or of a result
    static bool replacesName(Top top) { return top == TOP_PAST_COFFEE || top == TOP_LIVE; }   // the name of the profile in use
    Top topWanted(ActiveParameter active) const;
    // What is on the screen. It can differ from what is wanted for some passes: a graph waits for the ring, for its curve or for the fade out of
    // the temperature. (Not followed on the other screens: redrawScreen() starts again from the big temperature row.)
    Top topShown_ = TOP_TEMPERATURE;
    void showTop(Top top);
    void updateTop();                // the top becomes what is wanted, if it can now
    void frameWithArc();

    uint16_t dirty_ = DIRTY_NONE;

    Verdict verdict_;                   // of the coffee shown (see showVerdict())
    ScaleWord wordShown_ = WORD_NONE;   // the word on the screen
    void setVerdict(const Verdict &verdict);
    ScaleWord wordNow() const;
    void drawWord(ScaleWord word);

    // The ring around the screen: the progress arc of what runs, the ring of the settings mode (see ProgressRing.h)
    ProgressRing ring_;
    void stepRing(uint8_t most);   // ProgressRing::step(), timed
    uint32_t ringMicros_ = 0;      // see takeRingMicros()
    // Navigation: the selection of the editor has moved on, shown_ is still on the screen (see selectionMoved())
    bool navPending_ = false;
    uint32_t navAt_ = 0;
    bool leftRowFirst_ = false;   // the next pass draws the row that is left, small again; the row reached begins its fade in after it

    // Rolling digits (see DigitRoll.h): the number of the volume or of the duration that changes during an extraction rolls from the
    // old one to the new one. The frames are drawn by update().
    DigitRoll volumeRoll_, durationRoll_;
    uint32_t lastNow_ = 0;      // the time of the last update(): the rolls started by a redraw outside of update() use it
    void drawVolumeValue(int16_t value, uint8_t progress);
    void drawDurationValue(int16_t value, uint8_t progress);
    void stepRolls(uint32_t now);

    // Change of parameter (see FADE_OUT_MS in Config.h): the rows whose look changes fade out, then the new ones fade in.
    enum Row : uint8_t { ROW_TEMPERATURE, ROW_VOLUME, ROW_DURATION, ROW_WORD, ROW_COUNT };   // (ROW_WORD: the word of the scale of a coffee)
    // LOOK_GRAPH: a graph (or nothing, for a utility) in place of the temperature (see Top). It is no text: in a fade its half of the time
    // draws nothing.
    // LOOK_STEAM_SETPOINT: the steaming mode shows the setpoint being set (the measured temperature is LOOK_VALUE): a change between the two fades
    enum LookKind : uint8_t { LOOK_VALUE, LOOK_ERROR, LOOK_PREINFUSION, LOOK_FLOW_LIMIT, LOOK_PRESSURE, LOOK_CALIBRATION, LOOK_WAIT, LOOK_FLUSH, LOOK_WARM,
                              LOOK_STEAM_SETPOINT, LOOK_GRAPH, LOOK_WORD };   // (LOOK_WORD: the tag is the ScaleWord)
    // What a row shows: kind of the content, size of the digits, tag and number. Two rows with the same kind, size and tag differ only by the number.
    struct RowLook {
      uint8_t kind = LOOK_VALUE;
      uint8_t size = TEXT_SIZE_SMALL;
      uint8_t tag = PHASE_TAG_NONE;
      double value = 0.0;
      bool sameShape(const RowLook &other) const { return kind == other.kind && size == other.size && tag == other.tag; }
      bool operator==(const RowLook &other) const { return sameShape(other) && value == other.value; }
    };
    struct Fade {
      bool active = false;
      bool started = false;     // the start time is taken by the first update() after the change
      bool inOnly = false;      // no out phase: the fade begins with the new look (navigation of the settings mode)
      bool dimming = true;      // out phase (the old look) or in phase (the new one)
      bool drawn = false;       // a frame of the fade has been drawn: the next one can be drawn over it without erasing
      uint8_t level = 255;      // brightness of the last frame drawn
      RowLook from, to;
      uint32_t start = 0;
      uint32_t nextFrame = 0;
    };
    Fade fade_[ROW_COUNT];
    RowLook lookOf(Row row, ActiveParameter active) const;
    void drawLook(Row row, const RowLook &look, uint8_t brightness, bool erase = true);
    void drawContent(Row row, const RowLook &look, bool redrawTag);   // what render() and drawLook() draw of a row
    void makeRoomFor(Row row, const RowLook &look);   // before drawLook(): the top holds the temperature row if it is the one to be drawn
    Row tagRow() const { return utilityLayout() ? ROW_VOLUME : ROW_DURATION; }   // the row that holds the tag of the duration (WAIT, FLUSH)
    Row rowOf(ActiveParameter parameter) const;    // the row (volume, duration, temperature) that shows a parameter
    TextSize durationSize(ActiveParameter active) const;
    bool timeIsMain(ActiveParameter active) const;   // the duration has the large digits, not the volume: "Time" in the settings mode
    void resizeRow(Row row, const RowLook &before);    // fades to the look of the row now, if its shape changed
    uint16_t dirtyOf(Row row) const;
    uint16_t fadingRows() const;
    void dropHiddenTag(RowLook looks[2]) const;   // of the volume and of the duration, about to fade out
    bool canAnimate() const;   // a row can fade now: no steaming screen, nothing going dark, the fades are not switched off
    // A row changed (the state is already the new one): starts its fade from the look it had (before) to the look it has now. Only when the
    // look changed (its size, kind or tag; numberToo: its number too). false: nothing started, the caller marks the row dirty.
    bool fadeRow(Row row, const RowLook &before, bool numberToo);
    void startFade(Row row, const RowLook &before);
    void finishFades();      // the rows in a fade show their look as it is, at once
    void dropFade(Row row);  // the fade of this row stops where it is, nothing is drawn
    bool stepFades(uint32_t now);   // true: a frame was drawn

    BacklightFade backlight_;   // the fade of the backlight at a big change of the screen (see BacklightFade.h)
    bool screenOff_ = false;    // standbyScreenOff(): the backlight stays off

    uint32_t welcomeStartedAt_ = 0;     // when the welcome picture was shown (millis)
    bool standbyShown_ = false;         // the picture of the standby is on the screen: nothing else is drawn

};
