// PinInterrupts.cpp: the external interrupts of the Nano R4, the pulses of the flow sensors and the edges of the encoder (see Platform.h).
//
// The interrupt routines only note what came: no float, no decoding. The loop takes it with the interrupts masked, for the few
// microseconds of a copy. Nothing here goes beyond the Arduino API, so the host tests build this very file (test/stubs/Arduino.h raises the
// interrupts). It is right on ONE core: noInterrupts() masks no other one (the ESP32 gets its own file: docs/ARCHITECTURE.md, section 7).
#include "../../common/config/Config.h"
#include "Platform.h"

// ---------- Pulses of the flow sensors ----------
// 16 bits are enough: the counters are emptied every FLOW_UPDATE_MS (drivers/FlowSensor.cpp)
static volatile uint16_t pulsesIn = 0;
static volatile uint16_t pulsesOut = 0;

static void onPulseIn() { pulsesIn = (uint16_t)(pulsesIn + 1); }
static void onPulseOut() { pulsesOut = (uint16_t)(pulsesOut + 1); }

// One external interrupt per input, on the falling edge (the inputs have a pull-up). The pins need an interrupt channel:
// A1 and A2 have one (6 and 7), A0 has none (see PIN_FLOW_IN in Config.h). The pin has to be set as an input BEFORE
// attachInterrupt() on this core.
void platformPulsesBegin() {
  pinMode(PIN_FLOW_IN, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(PIN_FLOW_IN), onPulseIn, FALLING);
  pinMode(PIN_FLOW_OUT, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(PIN_FLOW_OUT), onPulseOut, FALLING);
}

FlowPulses platformPulsesTake() {
  FlowPulses pulses;
  noInterrupts();
  pulses.in = pulsesIn;
  pulses.out = pulsesOut;
  pulsesIn = 0;
  pulsesOut = 0;
  interrupts();
  return pulses;
}

FlowPulses platformPulsesWaiting() {
  FlowPulses pulses;
  noInterrupts();
  pulses.in = pulsesIn;
  pulses.out = pulsesOut;
  interrupts();
  return pulses;
}

// ---------- The edges of the encoder ----------
static uint8_t gaPin = 0;
static uint8_t gbPin = 0;

// The edges that the loop has not taken: written by the interrupt (at first + count), read by the loop (at first). The longest wait of the
// loop is the 1 s of a console whose reader stalls (ConsoleOut.h): 256 edges are 64 detents in that time, or a very fast turn whose contacts
// bounce. The time is kept on 16 bits, enough for the 65 s that no pass comes near (the watchdog).
static const uint16_t EDGES = 256;
static volatile uint8_t edgeLines[EDGES];
static volatile uint16_t edgeMs[EDGES];
static volatile uint16_t firstEdge = 0;
static volatile uint16_t edgeCount = 0;
static volatile bool edgesLost = false;   // the queue was full: nothing more is noted until the loop has been told

static uint8_t readLines() {
  return (uint8_t)((digitalRead(gaPin) == HIGH ? 0b10 : 0) | (digitalRead(gbPin) == HIGH ? 0b01 : 0));
}

static void onEncoderEdge() {
  const uint16_t now = (uint16_t)millis();
  const uint8_t lines = readLines();

  if (edgesLost || edgeCount >= EDGES) {
    edgesLost = true;
    return;
  }
  const uint16_t place = (uint16_t)((firstEdge + edgeCount) % EDGES);
  edgeLines[place] = lines;
  edgeMs[place] = now;
  edgeCount = (uint16_t)(edgeCount + 1);
}

void platformEncoderBegin(uint8_t pinGa, uint8_t pinGb) {
  pinMode(pinGa, INPUT_PULLUP);
  pinMode(pinGb, INPUT_PULLUP);

  noInterrupts();
  gaPin = pinGa;
  gbPin = pinGb;
  edgeCount = 0;
  edgesLost = false;
  interrupts();

  attachInterrupt(digitalPinToInterrupt(pinGa), onEncoderEdge, CHANGE);
  attachInterrupt(digitalPinToInterrupt(pinGb), onEncoderEdge, CHANGE);
}

bool platformEncoderTake(EncoderLook &look) {
  // The time is read once the interrupts are masked: read before, it could be older than an edge that comes meanwhile
  noInterrupts();
  const unsigned long now = millis();
  const bool edge = edgeCount > 0;

  if (edge) {
    look.lines = edgeLines[firstEdge];
    look.ms = now - (uint16_t)((uint16_t)now - edgeMs[firstEdge]);
    look.edgesLost = false;
    firstEdge = (uint16_t)((firstEdge + 1) % EDGES);
    edgeCount = (uint16_t)(edgeCount - 1);
  } else {
    look.lines = readLines();
    look.ms = now;
    look.edgesLost = edgesLost;
    edgesLost = false;
  }
  interrupts();

  return edge;
}
