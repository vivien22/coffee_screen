// plant.cpp: see plant.h

#include <cmath>
#include <cstdio>
#include "plant.h"
#include "replay.h"
#include "Arduino.h"
#include "SPI.h"
#include "src/common/config/Config.h"
#include "src/core/boiler/BoilerModel.h"
#include "src/hw/platform/Platform.h"

// The windows of the pressure transducer that wait for the firmware (test/stubs/ArduinoStubs.cpp)
extern PressureWindow stubPressureWindows[16];
extern int stubPressureCount;

static const double STEP_S = 0.001;

static bool waterThere = true;

// ---------- The water ----------

// The pump and the OPV, valve closed: docs/DOCUMENTATION.md, "Calibration of the flow sensors" (52 to 85 %, 2.5 to 11.4 bar); the pump alone gives
// 5 ml/s against no pressure
static const double PUMP_FREE_ML_S = 5.2;
static const double PUMP_FROM_LEVEL = 42;       // % of the dimmer
static const double OPV_ML_S = 0.53, OPV_ML_S_PER_BAR = 0.156;   // it leaks from the first bar...
static const double OPV_OPENS_BAR = 10, OPV_OPEN_ML_S_PER_BAR = 2;   // ...and opens: 10.6 bar with the pump at full power

// Chosen, not measured
static const double STRETCH_ML_PER_BAR = 0.35;  // the water that a bar more takes: how fast the pressure moves
static const double PUCK_SOAK_ML = 40;          // before the first drop
static const double PUCK_BAR_PER_ML_S = 4.5;    // the resistance of a wet puck, 9 bar for 2 ml/s...
static const double PUCK_DRY_BAR_PER_ML_S = 0.15;  // ...and of one that still fills: the pressure comes once it is full
static const int PUCK_FULL_SHARPNESS = 20;
static const double NO_PUCK_BAR_PER_ML_S = 0.15;
static const double DRIP_S = 0.6;               // the drops that are still on their way when the valve closes

static double bar = 0;
static double inMlS = 0, outMlS = 0;   // the pump, the OPV
static bool puckOn = false;
static double puckFactor = 1;          // a finer grind, or a coarser one
static double puckErosion = 0;         // the water through it opens it: 0.03 = half of its resistance is lost after 33 ml
static double puckWaterMl = 0;
static double puckPassedMl = 0;        // what went through it once it was wet
static double dripMl = 0;
static double cupMl = 0;               // everything that fell from the grouphead

static bool isOn(uint8_t pin) { return stubPins[pin] == HIGH; }

static double pumpMlS() {
  if (!waterThere || !isOn(PIN_PUMP_RELAY)) {
    return 0;
  }
  const double drive = (stubDimmer.regs[0x10] - PUMP_FROM_LEVEL) / (100 - PUMP_FROM_LEVEL);
  if (drive <= 0) {
    return 0;
  }
  const double highestBar = 3 + 29 * drive;
  const double flow = PUMP_FREE_ML_S * pow(drive, 0.7) * (1 - bar / highestBar);
  return flow > 0 ? flow : 0;
}

static double opvMlS() {
  double flow = fmin(1.5 * bar, OPV_ML_S + OPV_ML_S_PER_BAR * bar);
  if (bar > OPV_OPENS_BAR) {
    flow += OPV_OPEN_ML_S_PER_BAR * (bar - OPV_OPENS_BAR);
  }
  return flow;
}

// The water that leaves through the grouphead: to the puck, then to the cup
static double groupheadMlS() {
  if (!isOn(PIN_VALVE_RELAY)) {
    return 0;
  }
  if (!puckOn) {
    return bar / NO_PUCK_BAR_PER_ML_S;
  }
  const double soaked = fmin(puckWaterMl / PUCK_SOAK_ML, 1.0);
  return bar / (PUCK_DRY_BAR_PER_ML_S + (puckFactor * PUCK_BAR_PER_ML_S / (1 + puckErosion * puckPassedMl) - PUCK_DRY_BAR_PER_ML_S) * pow(soaked, PUCK_FULL_SHARPNESS));
}

// The pulses of a sensor, for a flow it reads
static void countPulses(double &waiting, double readMlS, double pulsesPerMl, uint8_t pin) {
  if (readMlS > 0) {
    waiting += readMlS * pulsesPerMl * STEP_S;
  }
  for (; waiting >= 1; waiting--) {
    stubInterrupt(pin);   // (nothing before the machine has started its sensors)
  }
}

static double heldProbe = 0;   // see "The boiler"

// A recorded coffee: its water, its pressure and its temperature are given
static bool stepReplay() {
  const bool ran = replayRuns();
  ReplayedWater water = {};
  const bool runs = replayStep(water);
  if (!ran) {
    return false;
  }
  inMlS = water.inMlS;
  outMlS = water.outMlS;
  bar = water.bar;
  cupMl += water.cupMlS * STEP_S;
  if (water.celsius) {
    heldProbe = water.celsius + TEMPERATURE_OFFSET;
    if (!runs) {
      plantSetBoiler(heldProbe);   // it is over: the boiler goes on from there
    }
  }
  return runs;
}

static void stepOwnWater() {
  inMlS = pumpMlS();
  outMlS = opvMlS();
  const double grouphead = groupheadMlS();
  bar = fmax(0.0, bar + (inMlS - outMlS - grouphead) * STEP_S / STRETCH_ML_PER_BAR);

  if (puckOn && puckWaterMl < PUCK_SOAK_ML) {
    puckWaterMl += grouphead * STEP_S;
  } else if (puckOn) {
    dripMl += grouphead * STEP_S;
    puckPassedMl += grouphead * STEP_S;
  }
  const double drops = dripMl * STEP_S / DRIP_S;
  dripMl -= drops;
  cupMl += drops;
}

static void stepWater() {
  if (!stepReplay()) {
    stepOwnWater();
  }

  // In reads the flow wrong, and the firmware corrects it (drivers/FlowInCorrection.h): here the same line the other way round
  static double inWaiting = 0, outWaiting = 0;
  const double pressureTerm = FLOW_IN_PRESSURE_ML_S_PER_BAR * fmax(0.0, bar - FLOW_IN_PRESSURE_FROM_BAR);
  countPulses(inWaiting, (inMlS - FLOW_IN_OFFSET_ML_S - pressureTerm) / FLOW_IN_GAIN, FLOW_K_FACTOR_IN, PIN_FLOW_IN);
  countPulses(outWaiting, outMlS, FLOW_K_FACTOR_OUT, PIN_FLOW_OUT);
}

// The transducer: a window of readings every PRESSURE_WINDOW_SAMPLES ms, in the queue of the stub (lost when nobody took the others)
static int readings = 0;

static void stepTransducer() {
  if (++readings < PRESSURE_WINDOW_SAMPLES) {
    return;
  }
  readings = 0;
  if (stubPressureCount < 16) {
    const double ratio = PRESSURE_ZERO_RATIO + bar * PRESSURE_SPAN_RATIO / PRESSURE_FULL_SCALE_BAR;
    stubPressureWindows[stubPressureCount++] = {(uint32_t)(ratio * PRESSURE_ADC_FULL * PRESSURE_WINDOW_SAMPLES), PRESSURE_WINDOW_SAMPLES};
  }
}

// ---------- The boiler: the model identified on the machine, the one its regulator holds (core/boiler/BoilerModel.h) ----------

static double element, block, probe;   // degrees C
static uint16_t rtdRegister = 0;

// The register of the MAX31865 (PT100, Callendar-Van Dusen), as the tests make it (test/stubs/MachineRig.h)
static void showProbe(double celsius) {
  const double ohms = RNOMINAL * (1 + 3.9083e-3 * celsius - 5.775e-7 * celsius * celsius);
  rtdRegister = (uint16_t)((uint16_t)(ohms / RREF * 32768.0 + 0.5) << 1);
}

// One byte of the SPI bus: the address of the RTD register, then its two bytes. Every other register reads 0 (no fault).
static uint8_t probeByte(uint8_t sent) {
  static int next = -1;
  if (sent != 0) {
    next = sent == 0x01 ? 0 : -1;
    return 0;
  }
  if (next < 0) {
    return 0;
  }
  return next++ == 0 ? (uint8_t)(rtdRegister >> 8) : (uint8_t)rtdRegister;
}

static int steps = 0;
static double heated = 0, water = 0;   // since the last step of the model

static void stepBoiler() {
  using namespace BoilerModel;
  static const int STEPS = (int)(PERIOD_S / STEP_S + 0.5);
  heated += isOn(PIN_HEATER_RELAY);
  water += inMlS - outMlS;
  if (++steps < STEPS) {
    return;
  }
  if (replayRuns() && heldProbe) {   // the temperature is recorded: the model waits
    steps = 0;
    heated = water = 0;
    showProbe(heldProbe);
    return;
  }
  const double e = element, b = block, p = probe;
  element = A[0][0] * e + A[0][1] * b + ELEMENT_C_PER_W * POWER_W * heated / STEPS;
  block = A[1][0] * e + A[1][1] * b;
  block += BLOCK_C_PER_W * (LOSS_W_PER_C * ROOM_C - WATER_J_PER_ML_C * fmax(0.0, water / STEPS) * (block - INLET_C));
  probe = A[2][1] * b + A[2][2] * p;
  steps = 0;
  heated = water = 0;

  showProbe(heldProbe ? heldProbe : probe);

  // Over 100 degrees the boiler makes its own pressure (Antoine), as the transducer shows in the steaming mode
  const double inside = probe - TEMPERATURE_OFFSET;
  if (inside > 100) {
    bar = fmax(bar, pow(10, 5.0768 - 1659.793 / (inside + 273.15 - 45.854)) - 1.013);
  }
}

// ---------- The scale: its lines on the console, as the bridge sends them (console/SerialConsole.h, w and a) ----------

static const unsigned long SCALE_PERIOD_MS = 100;
static const unsigned long TARE_TAKES_MS = 300;   // the order goes through the bridge and Bluetooth
static bool scaleOn = false;
static const double CUP_GRAMS = 120;   // the empty cup
static bool cupThere = true;
static double emptiedMl = 0;           // what fell before this cup was put on the scale
static double zeroGrams = CUP_GRAMS;
static double handGrams = 0;           // what a hand adds to the cup, or takes off
static unsigned long tareAt = 0;   // 0: none asked

static double gramsOnScale() { return (cupThere ? CUP_GRAMS + cupMl - emptiedMl : 0) + handGrams; }

static void stepScale() {
  if (!scaleOn) {
    return;
  }
  if (tareAt && stubNow >= tareAt) {
    zeroGrams = gramsOnScale();
    tareAt = 0;
  }
  if (stubNow % SCALE_PERIOD_MS == 0) {
    char line[24];
    snprintf(line, sizeof(line), "w %.1f\n", gramsOnScale() - zeroGrams);
    Serial.in += line;
  }
}

void plantHears(const std::string &printed) {
  if (printed.find("TARE") != std::string::npos) {
    tareAt = stubNow + TARE_TAKES_MS;
  }
}

void plantSetScale(bool on) {
  if (on && !scaleOn) {
    Serial.in += "a 80\n";
  }
  scaleOn = on;
}
void plantSetHand(double grams) { handGrams = grams; }
bool plantScale() { return scaleOn; }

void plantSetCup(bool there) {
  if (there && !cupThere) {
    emptiedMl = cupMl;
  }
  cupThere = there;
}
bool plantCup() { return cupThere; }

// ---------- The tank ----------

static int tankPercent = -1;

void plantSetTank(int percent) {
  tankPercent = percent;
  stubWaterSensor.present = percent >= 0;
  if (percent >= 0) {
    stubWaterSensor.micrometres = 1000UL * (WATER_LEVEL_EMPTY_MM - (WATER_LEVEL_EMPTY_MM - WATER_LEVEL_FULL_MM) * percent / 100);
  }
}
int plantTank() { return tankPercent; }

// ---------- All of it ----------

void plantBegin() {
  SPI.hook = probeByte;
  plantSetBoiler(DEFAULT_TEMPERATURE + TEMPERATURE_OFFSET);
}

void plantStep() {
  stepWater();
  stepTransducer();
  stepBoiler();
  stepScale();
}

void plantRestart() {
  readings = steps = 0;
  heated = water = 0;
  stubPressureCount = 0;
}

void plantFollow(const MachineSnapshot &snapshot) {
  const ExtractionState state = snapshot.state;
  const bool wanted = state == EXTRACTION_PREINFUSION || state == EXTRACTION_PREINFUSION_WAIT || state == EXTRACTION_RUNNING || state == EXTRACTION_MANUAL;
  if (wanted && !puckOn) {
    puckWaterMl = puckPassedMl = 0;   // a new coffee
  }
  puckOn = wanted;
}

void plantSetPuck(double factor, double erosion) {
  puckFactor = factor;
  puckErosion = erosion;
}
void plantSetWater(bool on) { waterThere = on; }
bool plantWater() { return waterThere; }

void plantHoldProbe(double celsius) {
  heldProbe = celsius;
  showProbe(celsius ? celsius : probe);
}

void plantSetBoiler(double celsius) {
  element = block = probe = celsius;
  steps = 0;   // what was heated before is forgotten too
  heated = water = 0;
  plantHoldProbe(0);
}

void plantReplay(bool weighed, double celsius) {
  plantSetScale(weighed);
  plantSetCup(true);
  zeroGrams = gramsOnScale();   // the cup is tared: the recorded weights start from 0
  bar = 0;
  if (celsius) {
    plantHoldProbe(celsius + TEMPERATURE_OFFSET);
  }
}

std::string plantText() {
  char text[120];
  snprintf(text, sizeof(text), "%.1f bar, pump %.1f ml/s, OPV %.1f ml/s, probe %.1f C, cup %.1f ml", bar, inMlS, outMlS, probe, cupMl);
  return text;
}
