/*
  ScreenController: what the screen shows and when it is redrawn.

  It holds the working values edited by the user (not saved yet), the selected parameter
  and the value currently shown in each field. Fields are redrawn only when marked dirty.
  The only module that calls Display.h; it knows nothing about the sensors or the heater,
  which are pushed to it through the show...() methods.
*/

#pragma once
#include <Arduino.h>
#include "../settings/Settings.h"
#include "Display.h"           // PhaseTag
#include "ParameterEditor.h"   // ActiveParameter, the settings being edited
#include "Blinker.h"
#include "DigitRoll.h"
#include "BacklightFade.h"
#include "../Config.h"


class ScreenController {
  public:
    // Initialize the display and show the welcome picture (the backlight goes on). The real screen is not drawn yet:
    // do what has to be done at start-up (it takes place while the picture is shown), then finishWelcome(),
    // update() and show().
    void begin(const Settings &settings);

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
    // again in full. Both do nothing if there is no welcome picture (WELCOME_MS 0): the screen is then left as it is.
    void enterStandby();
    void leaveStandby();
    // A long standby: the backlight goes off and stays off (nothing is drawn) until leaveStandby(). May be called again and again.
    void standbyScreenOff();

    // Call on every loop pass: blinking of the FLUSH / WARM tag and of the drop, redraw of the dirty fields.
    void update(uint32_t now);

    // ----- User actions -----
    // The selected parameter (in the navigation of the settings mode: the one the turns reached, even if it is not drawn yet)
    ActiveParameter activeParameter() const { return navPending_ ? navTarget_ : editor_.active(); }
    const Settings &settings() const { return editor_.settings(); }   // working values (may not be saved)

    void selectNextParameter();
    bool volumeAvailable() const { return editor_.volumeAvailable(); }

    // Navigation of the settings mode: turns `steps` notches (negative: back) from the selected parameter, wrapping around (see
    // ParameterEditor::moved()). The selection is known at once (activeParameter()); when the turns come fast only the parameter
    // finally reached is drawn, with its fade, NAVIGATION_SETTLE_MS after the last turn (no fade of the ones passed). settleNavigation()
    // draws it now (the machine calls it before an edit starts).
    void moveSelection(int16_t steps);
    void settleNavigation();

    // The progress arc of a held encoder (the machine only calls it when nothing runs): done goes from 0 to 1. releaseHoldArc() says it is
    // over: the ring is emptied (clearHoldArc(), nothing running) or left to what has taken it over (an extraction started).
    void showHoldArc(float done);
    void clearHoldArc();
    void dropHoldArc() { holdArc_ = false; }

    // Settings changed from the phone while nothing runs: the volume is selected and the screen shows the ready state with them
    void applySettings(const Settings &settings);

    // The volume (the main parameter) is selected again, from whichever parameter was being set (the values stay as they are).
    void selectVolume() { if (activeParameter() != PARAMETER_VOLUME) activate(PARAMETER_VOLUME); }

    // Steaming mode: the screen shows the temperature alone, in large digits (the rest of the screen is cleared); the encoder sets
    // the steaming temperature (shown STEAM_SETPOINT_SHOW_MS after each turn, then the measured one again). leaveSteaming()
    // draws the real screen again in full, with the volume selected. Both change the screen through the fade of the backlight (see
    // BACKLIGHT_FADE_OUT_MS): the new screen is drawn by update() once the backlight is off.
    // leaveSteaming(true) keeps the steaming screen with COOLDOWN in place of STEAM (the boiler is cooled down, see
    // boiler/BoilerCooldown.h) until endCooldown(), which draws the real screen.
    void enterSteaming();
    void leaveSteaming(bool cooldown = false);
    void endCooldown();
    bool steaming() const { return steaming_; }
    bool coolingDown() const { return cooldown_; }


    // Calibration of the loss (see ParameterEditor.h). applyCalibration(netMl): the double push that validates CAL; netMl is
    // In - Out of the extraction; corrects settings().loss and selects the volume again; if the value was not changed, nothing is
    // corrected and CAL stays selected (the caller goes on to the next parameter). Returns the loss. CAL leaves the cycle.
    void offerCalibration(uint16_t estimateMl) { editor_.offerCalibration(estimateMl); }
    void withdrawCalibration() { editor_.withdrawCalibration(); }
    float applyCalibration(float netMl, float *loss = nullptr);
    // The cup weighed by the scale corrects the loss (ParameterEditor::calibrateByWeight()); true when it changed (the caller saves it)
    bool calibrateByWeight(float netMl, float weightG, float *loss = nullptr) { return editor_.calibrateByWeight(netMl, weightG, loss); }
    bool calibrationAvailable() const { return editor_.calibrationAvailable(); }
    bool calibrationChanged() const { return editor_.calibrationChanged(); }   // a weight was entered in CAL
    uint8_t calibrationWeight() const { return (uint8_t)editor_.calibrationValue(); }

    // The profile screen (asked by the user 2026-12-06, variant B of the previews): a turn of the encoder at rest fades the whole screen
    // out with the backlight (PROFILE_FADE_OUT_MS), draws "PROFILE", the short name of the profile and its dots in the dark, and fades the
    // backlight in (PROFILE_FADE_IN_MS). That first turn shows the profile in use; the next ones change it: only the dots and the numbers scroll, the name stays and gives way to the new one PROFILE_NAME_DELAY_MS after the last turn. PROFILE_NAME_SHOW_MS
    // after the last turn the usual screen comes back the same way. Returns true (the caller saves the settings) when the profile
    // changed.
    bool selectProfile(int16_t delta);
    bool profileScreen() const { return profileScreen_; }
    // Back to the usual screen now (any other action: a button, the settings mode, an extraction)
    void leaveProfileScreen();

    // Add delta to the selected parameter, kept between VALUE_MIN and its maximum
    // (VOLUME_MAX, PREINFUSION_MAX_ML, PREINFUSION_WAIT_MAX_SECONDS, FLUSH_MAX_SECONDS, TEMPERATURE_MAX).
    // Returns true if the value changed.
    bool adjustActiveParameter(int16_t delta);


    // ----- Machine state to show -----
    void showLiveTemperature(uint32_t now, double celsius);
    // Temperature sensor fault: "ERR" replaces the live temperature until showLiveTemperature() is
    // called again (the setpoint is still shown while it is edited). Call it on every pass.
    void showTemperatureError();
    void showHeaterState(bool on);
    // The pressure transducer (PRESSURE_SENSOR): present = it is fitted and read; extracting = something runs (extraction, flush, warm up).
    // While both are true the top of the screen is compact: a pressure row (gauge) and a smaller temperature row in place of the
    // thermometer and the temperature (the mockup validated by the user, 2026-12-06); at rest the usual screen comes back. In the steaming
    // mode the pressure is shown under STEAM when the transducer is present. valid false: "--" (fault, not filtered yet). Call it on
    // every pass; the pressure is drawn again at most every PRESSURE_DISPLAY_MS, only when its text changes.
    void showPressure(uint32_t now, bool present, bool extracting, float bar, bool valid);

    // The settings mode (asked by the user 2026-12-06): the row of the parameter being set blinks, shown SETTINGS_BLINK_ON_MS, fading out,
    // hidden SETTINGS_BLINK_OFF_MS, fading in (SETTINGS_BLINK_FADE_MS each); a turn or a change of parameter shows it at once and starts
    // again. Call it on every pass.
    void setSettingsBlink(bool on);
    // The settings mode itself (since 2026-12-08 a navigation, where nothing blinks, and an edit, where the row does): the whole ring
    // stays lit and "Time" shows its duration large in both. Call it on every pass; leaving the mode stops the blinking too.
    void setSettingsMode(bool on);
    bool settingsRowHidden() const { return blinkPhase_ != BLINK_SHOWN; }   // not at full brightness (fading or hidden)
    bool compact() const { return compact_; }
    void showExtractionStarted(bool keepArc = false);   // keepArc: a warm up that goes on from a flush
    void showExtractionProgress(uint16_t volumeMl, uint16_t durationSeconds);

    // The progress arc around the screen (AUTO only): netMl is the water that went through the machine (In - Out); the arc is complete when it
    // reaches the target volume plus the loss. Call it on every pass of an extraction; the arc stays as it is after the last call and goes
    // with showReady() or the next extraction.
    // waitSeconds: the seconds of the wait of the pre-infusion that went by (see ARC_WAIT_ML_PER_S): the arc goes on while no water flows.
    // waitTotalSeconds: the whole wait of the profile that runs; negative: the one of the settings.
    void showWaterSent(float netMl, float waitSeconds = 0.0f, float waitTotalSeconds = -1.0f, float lossMl = -1.0f);   // lossMl < 0: the setting

    // The arc of a flush or of a warm up: done goes from 0 to 1, call it on every pass. startFlushArc() empties the ring for a flush.
    void showArcProgress(float done);
    void startFlushArc();
    void clearArc() { arcTarget_ = 0; }   // the end of an extraction, a flush or a warm up

    // Pre-infusion: the volume field counts down the millilitres left to send, with the "PRE" tag;
    // the duration of the extraction runs as usual.
    void showPreinfusion(uint16_t mlLeft, uint16_t durationSeconds);

    // Pre-infusion wait: the duration field counts down the seconds left, with the "WAIT" tag.
    void showPreinfusionWait(uint16_t volumeMl, uint16_t secondsLeft);

    // Ready for the next extraction: the target volume and a duration of 0 s are shown, no tag.
    // In MANUAL mode the volume is 0 (no target).
    void showReady();

    // Flush: the "FLUSH" tag is shown after the duration. While waiting for the push the duration is
    // the one of the extraction; while flushing it counts down the seconds left in the flush and
    // the tag blinks (flushing = true). The volume shown is the one of the extraction.
    void showFlush(uint16_t volumeMl, uint16_t secondsLeft, bool flushing);

    // Warm up of the cup: the volume and the duration, the "WARM" tag blinking after the duration.
    void showWarm(uint16_t volumeMl, uint16_t seconds);

    // No-water error: the drop icon blinks (DROP_BLINK_MS) while true, and is shown again when false.
    // Call it on every pass: it only acts when the value changes.
    void showNoWater(bool error);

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

  private:
    bool batteryShown() const { return battery_ != NO_BATTERY && volumeTagShown_ == PHASE_TAG_NONE; }
    // The number of the volume field: the volume given, the weight or the battery of the scale
    int16_t volumeField(int16_t volume) const { return batteryShown() ? battery_ : weightShown() ? weightTenths_ : volume; }
    bool weightShown() const { return weightTenths_ != NO_WEIGHT && volumeTagShown_ == PHASE_TAG_NONE; }
    // The tag of the volume field as it is drawn: the one of the phase, or PHASE_TAG_GRAMS for the volume in grams
    PhaseTag volumeTag() const {
      return batteryShown() ? PHASE_TAG_BATTERY
             : weightShown() ? PHASE_TAG_WEIGHT
             : (volumeTagShown_ == PHASE_TAG_NONE && volumeInGrams_) ? PHASE_TAG_GRAMS : volumeTagShown_;
    }

    enum DirtyFlags : uint8_t {
      DIRTY_NONE        = 0,
      DIRTY_VOLUME      = 1 << 0,   // the whole field: number, unit and tag
      DIRTY_TEMPERATURE = 1 << 1,
      DIRTY_DURATION    = 1 << 2,   // the whole field: number, unit and tag
      DIRTY_HEATER      = 1 << 3,
      DIRTY_DURATION_NUMBER = 1 << 4,   // the number only: the tag already on the screen is kept
      DIRTY_TAG         = 1 << 5,   // the tag of the duration only: it blinks
      DIRTY_VOLUME_NUMBER = 1 << 6,   // the number of the volume only: the tag already on the screen is kept
      DIRTY_PRESSURE    = 1 << 7,   // the pressure row (compact top) or the pressure under STEAM
      DIRTY_ALL_VALUES  = DIRTY_VOLUME | DIRTY_TEMPERATURE | DIRTY_DURATION
    };

    void render(uint32_t now);
    void redrawScreen();                        // the real screen (or the steaming one) in full
    void changeScreen(bool fast = false);       // a big change of the screen: the backlight fades out, the new screen is drawn in the dark, the backlight fades in (fast: the profile screen)
    void drawNewScreen();                       // the new screen as the state says (steaming, standby picture, brewing), over a cleared screen
    bool canDraw() const;                       // the screen shows what the state describes: no drawing on a screen about to be replaced
    void activate(ActiveParameter next, bool animate = false, bool modeChange = false);   // select a parameter and show it (animate: the rows fade, see FADE_OUT_MS)
    uint8_t dirtyOfSetting(ActiveParameter parameter) const;   // the part of the screen that shows a parameter being set
    // The tags of the duration field that blink while the water runs
    static bool blinkingTag(uint8_t tag) { return tag == PHASE_TAG_FLUSH || tag == PHASE_TAG_WARM; }
    void showExtractionValues(uint16_t volumeValue, PhaseTag volumeTag, uint16_t durationValue, PhaseTag durationTag);

    ParameterEditor editor_;   // the settings being edited and the parameter selected

    // What each field shows
    int16_t volumeShown_ = 0;
    int16_t durationShown_ = 0;
    PhaseTag volumeTagShown_ = PHASE_TAG_NONE;     // tag drawn in the volume field
    bool volumeInGrams_ = false;                    // see showVolumeInGrams()
    int16_t weightTenths_ = NO_WEIGHT;              // see showWeight()
    int8_t battery_ = NO_BATTERY;                   // see showScaleBattery()
    PhaseTag durationTagShown_ = PHASE_TAG_NONE;   // tag drawn in the duration field

    Blinker tagBlink_{FLUSH_BLINK_MS, false};   // the "FLUSH" / "WARM" tag blinks during the flush and the warm up
    Blinker dropBlink_{DROP_BLINK_MS, true};    // the drop icon blinks while there is no water (it disappears at once)
    double temperatureShown_ = 0.0;

    bool steaming_ = false;               // steaming mode: only the temperature is shown
    bool cooldown_ = false;               // the cooldown after it: the same screen, COOLDOWN in place of STEAM
    bool steamScreen() const { return steaming_ || cooldown_; }
    void showBrewing();
    bool profileScreen_ = false;          // see selectProfile()
    uint8_t profileIndexShown_ = 0;       // the profile the dots of the profile screen show
    uint8_t profileNameIndex_ = 0;        // the profile whose name is on that screen
    uint32_t profileNameUntil_ = 0;
    uint32_t profileTurnedAt_ = 0;        // the last turn: the name follows PROFILE_NAME_DELAY_MS after it
    bool profileMoved_ = false;           // a turn: the dots and the number are to be moved
    bool profileNamePending_ = false;     // the name stays while the profiles scroll, the new one is awaited
    uint8_t profileNumber() const;        // the number of the profile of the settings: its place in the menu, from 1
    // The fade from the old name to the new one once the scrolling has stopped
    bool profileFading_ = false;
    uint32_t profileFadeStart_ = 0;
    uint32_t profileFrameAt_ = 0;
    void drawProfileScreen();             // over a cleared screen
    void dropProfileScreen();             // replaced by another screen: its fade, roll and awaited name are dropped
    // The number under the chosen dot and its horizontal roll (see PROFILE_ROLL_MS)
    void showProfilePosition();
    void stepProfileRoll(uint32_t now);
    bool profileRolling_ = false;
    bool profileRollStarted_ = false;
    int8_t profileDirection_ = 1;         // the way of the last turn
    uint8_t numberShown_ = 1;
    uint8_t numberPrevious_ = 1;
    int16_t numberX_ = 120;
    int16_t numberFrom_ = 120;
    int16_t numberTo_ = 120;
    uint32_t profileRollStart_ = 0;
    uint32_t profileRollFrameAt_ = 0;
    void stepProfileName(uint32_t now);
    bool steamSetpointShown_ = false;     // steaming: the setpoint is shown (just set), not the measured temperature
    uint32_t steamSetpointUntil_ = 0;
    double liveTemperature_ = 0.0;
    int16_t temperatureKey_ = -1;       // last displayed live temperature (tenths), -1 = none
    bool temperatureError_ = false;     // sensor fault: "ERR" is shown instead of the live temperature
    bool temperatureErrorShown_ = false; // "ERR" is on the screen now (it is not drawn again while it is)
    uint32_t lastTemperatureAt_ = 0;

    bool heaterShown_ = false;
    bool heaterKnown_ = false;

    // The pressure (see showPressure())
    bool settingsBlink_ = false;        // see setSettingsBlink()
    bool settingsMode_ = false;         // see setSettingsMode()
    enum BlinkPhase : uint8_t { BLINK_SHOWN, BLINK_FADE_OUT, BLINK_HIDDEN, BLINK_FADE_IN };
    uint8_t blinkPhase_ = BLINK_SHOWN;  // (a BlinkPhase) out of BLINK_SHOWN the drawings of the row wait
    uint8_t blinkLevel_ = 255;          // brightness of the last frame of a fade
    uint32_t blinkFrameAt_ = 0;         // the time of the next frame
    uint8_t settingsRow_ = 0;           // the row that blinks (a Row)
    uint32_t settingsBlinkAt_ = 0;      // the start of the phase
    void stepSettingsBlink(uint32_t now);
    void stepBlinkFrame(uint32_t now, uint8_t level);
    void showSettingsRow();             // shown again at once, the time shown starts again
    bool compact_ = false;              // the top of the screen is compact (wanted, and drawn as such unless the screen is about to change)
    bool pressurePresent_ = false;
    float pressureShown_ = 0.0f;
    bool pressureValidShown_ = false;
    int16_t pressureKey_ = -2;          // the text shown: tenths of bar, -1 = "--", -2 = none
    uint32_t lastPressureAt_ = 0;
    static int16_t pressureKeyOf(float bar, bool valid);
    void setCompact(bool compact);

    uint8_t dirty_ = DIRTY_NONE;

    // Progress arc (AUTO extraction, see ARC_SEGMENTS in Config.h): arcTarget_ segments are wanted, arcShown_ are on the screen.
    // update() draws the missing ones a few at a time (stepArc); a smaller target (or the end) erases the ring first.
    uint8_t arcTarget_ = 0;
    uint8_t arcShown_ = 0;
    bool holdArc_ = false;      // the ring shows the hold of the encoder (see showHoldArc())
    // Navigation: the parameter on the screen while the selection of the editor has moved on (see moveSelection())
    bool navPending_ = false;
    ActiveParameter navTarget_ = PARAMETER_VOLUME;   // the parameter reached; editor_.active() is the one on the screen until then
    uint32_t navAt_ = 0;
    bool arcErase_ = false;
    void stepArc(uint8_t most);
    // The blinking of the ring in the settings mode, with the row being set (see SETTINGS_BLINK_ON_MS)
    void breatheRing(uint32_t now);
    bool ringStarted_ = false;
    uint8_t ringLevel_ = 255;   // the brightness the ring has on the screen
    uint32_t ringStart_ = 0;
    uint32_t ringFrameAt_ = 0;

    // Rolling digits (see DigitRoll.h): the number of the volume or of the duration that changes during an extraction rolls from the
    // old one to the new one. The frames are drawn by update().
    DigitRoll volumeRoll_, durationRoll_;
    uint32_t lastNow_ = 0;      // the time of the last update(): the rolls started by a redraw outside of update() use it
    void drawVolumeValue(int16_t value, bool redrawTag, uint8_t progress);
    void drawDurationValue(int16_t value, bool redrawTag, uint8_t progress);
    void stepRolls(uint32_t now);

    // Change of parameter (see FADE_OUT_MS in Config.h): the rows whose look changes fade out, then the new ones fade in.
    enum Row : uint8_t { ROW_TEMPERATURE, ROW_VOLUME, ROW_DURATION, ROW_COUNT };
    // LOOK_STEAM_SETPOINT: the steaming mode shows the setpoint being set (the measured temperature is LOOK_VALUE): a change between the two fades
    enum LookKind : uint8_t { LOOK_VALUE, LOOK_ERROR, LOOK_PREINFUSION, LOOK_FLOW_LIMIT, LOOK_CALIBRATION, LOOK_WAIT, LOOK_FLUSH, LOOK_WARM,
                              LOOK_STEAM_SETPOINT };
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
    Row rowOf(ActiveParameter parameter) const;    // the row (volume, duration, temperature) that shows a parameter
    TextSize durationSize(ActiveParameter active) const;
    bool timeBeingSet(ActiveParameter active) const;   // "Time" in the settings mode, on its duration
    void resizeRow(Row row, const RowLook &before);    // fades to the look of the row now, if its shape changed
    uint8_t dirtyOf(Row row) const;
    uint8_t fadingRows() const;
    bool canAnimate() const;   // a row can fade now: no steaming screen, nothing going dark, the fades are not switched off
    // A row changed (the state is already the new one): starts its fade from the look it had (before) to the look it has now. Only when the
    // look changed (its size, kind or tag; numberToo: its number too). false: nothing started, the caller marks the row dirty.
    bool fadeRow(Row row, const RowLook &before, bool numberToo);
    void finishFades();      // the rows in a fade show their look as it is, at once
    void stepFades(uint32_t now);

    BacklightFade backlight_;   // the fade of the backlight at a big change of the screen (see BacklightFade.h)
    bool screenOff_ = false;    // standbyScreenOff(): the backlight stays off

    // When the welcome picture was shown (millis). The last member, and only with a picture: a member in the middle
    // of the class moves the ones after it, and the far ones of an object cost more code on the AVR.
#if WELCOME_MS > 0
    uint32_t welcomeStartedAt_ = 0;
    bool standbyShown_ = false;         // the picture of the standby is on the screen: nothing else is drawn
#endif

};
