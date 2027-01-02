/*
  SafetyRules: the rules of the safeties that MachineControl carries out, and the list of ALL the safeties of the machine.

  Each function takes measures and states and says whether its rule is broken: nothing is kept, nothing is stopped here. Who asks, when
  (its place in the pass) and what is done about it stay in MachineControl: the pump and the valve, the journal, the messages. One function per
  rule, on purpose: two rules that look alike were decided apart and may change apart.

    rule                 asked by                                     what is done
    overpressure()       checkPressure(), every pass, every mode      everything stops, locked until a reboot, journalled
    utilityFault()       checkUtilityPressure(), every pass           the programme stops (a flush too, should one run)
    utilityRefused()     startExtraction()                            the programme does not start
    tankIsEmpty()        whatever starts with water (tankEmpty())     it does not start; what runs is never stopped by it
    dimmerFault()        checkDimmerFault(), after the dimmer         the pump stops, the extraction ends in error
    contactsFault()      checkContactsFault(), after the dimmer       the same, and nothing that needs water starts (waterRefused())
    contactsHeaterOff()  updateHeater(), every pass                   the heater is off until the buttons are read again
    pressureRefused()    startPushed()                                a profile that needs the pressure does not start; the others do, and what runs goes on
    blindStart()         checkBlindStart(), every pass                such a profile, started before the first verdict on the transducer, ends in error
    probeFaultRefused()     startPushed()                             no extraction starts until a reboot, but a utility; the one that runs goes on
    probeSilentHeaterOff()  updateHeater(), every pass                the heater is off until the probe is read again; nothing else changes. A chip that
                                                                      lost its configuration counts as not read (TemperatureSensor::sample())

  The safeties that are NOT here: each keeps a state or a time of its own, or is a step of a sequence, and is simpler to read where it is.

    the water does not come in     NoFlowWatch.h (the rule), ExtractionController::waterMissing() (what is done: a pause, or an error);
                                   a pause nobody ends, that one or the one of a utility by the hand: ExtractionController::pauseExpired()
    an extraction too long         ExtractionController::tooLong() (DURATION_MAX)
    the blind basket forgotten     ExtractionController::nextPhaseOrEnd() (END_NO_BASKET)
    no flush, no warm up with a    MachineControl::startFlush(), startWarm(). What could still start a flush under a utility: a choice of the
    utility                        utility that crosses its start (the screen one pass behind); utilityFault() then keeps the basket safe
    descaler in the boiler         ExtractionController::descaling(): locked in "Descale" until its grouphead is rinsed. MachineControl::descaleFault(): the
                                   transducer, the dimmer or the buttons pause it where it is, the pump off in the same pass; the overpressure ends it,
                                   and the lock stays
    nothing starts after a fault   ExtractionController (the no-water error, until the start button), PumpController::lock() (the overpressure,
                                   until a reboot: its latch)
    the transducer                 drivers/PressureSensor: the windows in a row that make an overpressure (overLimit()), a reading over the
                                   range (saturated()), a fault (valid())
    the dimmer that is silent      drivers/PumpDimmer: silent()
    the calibration (line c)       pump/PressureCalibration: its own ceiling (PRESSURE_CAL_STOP_BAR), no water, transducer lost, times
    the cooldown of the boiler     boiler/BoilerCooldown: no water, no probe, its largest volume and time
    the probe                      drivers/TemperatureSensor::fail(): one faulty reading, until a reboot; what it refuses: probeFaultRefused()
    the heater                     boiler/HeaterController::update(): off without a valid probe, or HEATER_OVERHEAT_C over the setpoint; it carries
                                   out probeSilentHeaterOff() too
    the machine switched off       MachineSwitch.h, MachineControl::checkMachineSwitch(): everything stops, a restart when it is switched on again
    a restart by the network       MachineControl::restartAtRest(): never over a fault that it would clear (faultLatched()), only on the ESP32
    the machine forgotten          MachineModes: the timeout of the steaming mode, the standby
    the loop that hangs            the watchdog (platform/Platform.h, coffee_screen.ino); the outputs off first at a start (beginOutputs())
    the loop that waits            no write of the data flash while the pump may have to stop (flashQuiet()); the short wait of the console
                                   (platform/ConsoleOut.h)

  None of them replaces an independent thermal fuse.

  Pure logic (no Arduino, no state): test/test_safety_rules.cpp.
*/

#pragma once
#include <stdint.h>
#include "../../common/config/Config.h"
#include "../../common/model/ExtractionState.h"

// What a utility programme ("Clean"), or a flush under one, must stop for
enum UtilityFault : uint8_t {
  UTILITY_OK,
  UTILITY_BLIND,        // the programme runs on a pressure that cannot be trusted
  UTILITY_BASKET_IN     // a flush runs against the blind basket (none starts with a utility chosen: a backstop)
};

class SafetyRules {
  public:
    // The overpressure safety (PRESSURE_MAX_BAR, asked by the user 2026-12-06).
    // overLimit, saturated: PressureSensor's, each PRESSURE_MAX_WINDOWS windows in a row. locked: it has already been carried out.
    // A reading over the top of the range while the pump runs counts too (asked by the user 2026-12-11): a pressure that jumped over
    // what the transducer reads within PRESSURE_MAX_WINDOWS windows would otherwise be only a "fault" and the pump would go on.
    static bool overpressure(bool overLimit, bool saturated, uint8_t pumpLevel, bool locked) {
      const bool over = overLimit || (saturated && pumpLevel > 0);
      return over && !locked;
    }

    // With a utility chosen the blind basket may be in place, and nothing but the regulation then keeps the pressure under the overpressure lock:
    // - its programme does not run on a transducer that cannot be trusted (the pump of a regulated phase would go to full power, which a coffee
    //   accepts); utilityRefused() does not let it start either;
    // - no flush starts with a utility chosen (MachineControl::startFlush()); one that runs all the same, which nothing regulates, stops when the
    //   pressure shows that the basket is still there.
    static UtilityFault utilityFault(bool utility, ExtractionState state, bool pressureValid, float bar, float rateBarPerS) {
      if (!utility) {
        return UTILITY_OK;
      }
      if (state == EXTRACTION_MANUAL && !pressureValid) {
        return UTILITY_BLIND;
      }
      if (state == EXTRACTION_FLUSHING && pressureValid && bar >= UTILITY_PRESSURE_BAR && rateBarPerS >= UTILITY_FLUSH_RISE_BAR_S) {
        return UTILITY_BASKET_IN;
      }
      return UTILITY_OK;
    }

    // The programme of a utility does not start without a pressure to trust (the screen says "No sensor")
    static bool utilityRefused(bool utility, bool pressureValid) { return utility && !pressureValid; }

    // The sensor of the tank reads 0 %: nothing that needs water starts (extraction, flush, warm up, steaming mode, cooldown; the owner,
    // 2026-12-23), the blinking drop says why. Without a sensor, or once it is lost, the level is -1: nothing is refused.
    static bool tankIsEmpty(int8_t percent) { return percent == 0; }

    // The dimmer hung while the pump runs: nobody knows its power any more
    static bool dimmerFault(bool silent, uint8_t pumpLevel) { return silent && pumpLevel > 0; }

    // The buttons are not read any more while the pump runs: nobody could stop it (the owner, 2026-12-28). Only on a board whose buttons go through
    // an expander (platform/Contacts.h)
    static bool contactsFault(bool lost, uint8_t pumpLevel) { return lost && pumpLevel > 0; }

    // The same loss, whatever runs: nobody can switch the machine off either (the ON/OFF contact is on the same expander), so it does not heat. The
    // heating comes back with the buttons (the owner, 2026-12-28)
    static bool contactsHeaterOff(bool lost) { return lost; }

    // The transducer is known to give nothing (PressureSensor::gone()), lost or never good since the start: only the profiles that need it
    // (Settings::needsPressure(): "Flat", "Adaptive") do not start, the others work without it (the owner, 2027-01-02; from 2026-12-28 no coffee started). A
    // flush and a warm up start too. The coffee that runs when it is lost goes on, at full power where it regulated the pressure (the owner, 2026-12-28).
    // In all of these overpressure() sees nothing: only the OPV limits the pressure.
    static bool pressureRefused(bool needsPressure, bool gone) { return needsPressure && gone; }

    // The start button acts at once, also in the first 100 ms or so, before the transducer had the time to be good or faulty: the start is not refused
    // then. If the verdict is "never good", it ends when its profile needs the pressure, as the start would have been refused a moment later; any other
    // goes on. needsPressure: of the extraction that runs, or of the last one under a flush or a warm up, which go on.
    static bool blindStart(bool needsPressure, bool neverGood, ExtractionState state) {
      const bool coffee = state == EXTRACTION_PREINFUSION || state == EXTRACTION_PREINFUSION_WAIT || state == EXTRACTION_RUNNING ||
                          state == EXTRACTION_MANUAL;
      return needsPressure && neverGood && coffee;
    }

    // The probe failed: the heater is off until a reboot (TemperatureSensor::fail()). The coffee in progress goes to its end, a pause included; no other
    // starts (the owner, 2026-12-28). A utility, a flush and a warm up do: they need no heat.
    static bool probeFaultRefused(bool probeValid, bool utility) { return !probeValid && !utility; }

    // The probe is good but has not been read for PROBE_SILENT_MS: its temperature is too old to heat on (the owner, 2026-12-28), and HEATER_OVERHEAT_C would
    // see nothing. Not a fault: nothing is latched, no coffee is stopped nor refused, and the heating comes back with the next reading.
    // sinceReadingMs: TemperatureSensor::sinceReading()
    static bool probeSilentHeaterOff(bool probeValid, uint32_t sinceReadingMs) { return probeValid && sinceReadingMs > PROBE_SILENT_MS; }
};
