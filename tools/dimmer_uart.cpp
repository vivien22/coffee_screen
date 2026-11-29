// dimmer_uart: checks the pump dimmer (RobotDyn DimmerLink in UART mode, 115200 8N1) from the Nano R4, read only.
// Wiring: yellow wire (TX of the module) on D0 (RX), blue wire (RX of the module) on D1 (TX): the hardware UART Serial1. VCC 5 V, GND.
// First the lines, with the UART off: how often D0 and D1 are at 1 during 200 ms without any pull-up (a line driven by
// the TX of the module: 100 %, a free one: anything), then their level with the pull-ups of the R4. If one stays at 0 with its pull-up
// (module not powered, line to GND), the UART is NOT started (the outputs of the R4 are limited to 8 mA), new test every 3 s.
// Then each line is pulled to 0 for about 1 us (too short for a start bit), released, and the time it takes to come back to 1 is
// measured (20 times, up to 2 us): at once = driven by the TX of the module, a bit later = a resistor, never = nothing holds it.
// If D1 comes back at once and D0 does not, the two wires look swapped: the hardware UART is NOT started (its TX would face the TX of
// the module), a software serial is used in the other direction (RX D1, TX D0).
// The answers are counted in series of 25 requests, 200 ms apart: "quiet" (nothing printed on the USB during the exchange) and
// "printing" (the USB is written while the answer arrives), to see if the USB makes the Nano lose bytes.
// The requests, one after the other: 02 52 (mains frequency, answer 00 32 = 50 Hz) and 02 47 00 (level, answer 00 LEVEL). No level and no mode is
// written. If the Nano receives its own bytes (echo), the UART is stopped and the lines are tested again.
// The module stays silent until it has seen the mains: L / N must be powered BEFORE (or with) its VCC.
// Flash it with: pio run -e dimmer_uart -t upload, read it with a serial monitor (115200), then flash the machine again: pio run -t upload.
#include <Arduino.h>
#include <SoftwareSerial.h>

static const uint16_t FAST_NS = 600;   // a line back at 1 before this is driven (or has a strong pull-up)
static SoftwareSerial swappedSerial(1, 0);   // RX D1, TX D0
static Stream *port = &Serial1;
static bool swapped = false;
static bool uartOn = false;
static uint8_t highD0, highD1;       // % of the samples at 1 without pull-up
static uint8_t pulledD0, pulledD1;   // level with the pull-ups

// The return to 1 of a line after a short pull to 0: D0 is P301, D1 is P302
struct Recovery {
  uint8_t stuckHigh;   // times the line was still read at 1 while pulled to 0 (a strong output against the pin)
  uint8_t never;       // times it was not back at 1 after the 2 us
  uint16_t minNs, maxNs;
};
static Recovery recovery[2];

static void measureRecovery(uint8_t pin) {
  const uint16_t mask = 1u << (pin == 0 ? 1 : 2);
  const uint32_t mhz = SystemCoreClock / 1000000UL;
  Recovery &r = recovery[pin];
  r = {0, 0, 0xFFFF, 0};
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
  for (uint8_t i = 0; i < 20; i++) {
    pinMode(pin, INPUT_PULLUP);
    delay(2);
    pinMode(pin, INPUT);
    noInterrupts();
    R_PORT3->PODR &= (uint16_t)~mask;
    uint32_t start = DWT->CYCCNT;
    R_PORT3->PDR |= mask;
    while (DWT->CYCCNT - start < mhz) {
    }
    const bool high = R_PORT3->PIDR & mask;
    R_PORT3->PDR &= (uint16_t)~mask;
    start = DWT->CYCCNT;
    uint32_t elapsed = 0;
    bool back = false;
    while (!back && elapsed < 2 * mhz) {
      back = R_PORT3->PIDR & mask;
      elapsed = DWT->CYCCNT - start;
    }
    interrupts();
    pinMode(pin, INPUT_PULLUP);
    r.stuckHigh += high;
    if (back) {
      const uint16_t ns = elapsed * 1000UL / mhz;
      r.minNs = min(r.minNs, ns);
      r.maxNs = max(r.maxNs, ns);
    } else {
      r.never++;
    }
  }
}

static void printRecovery(uint8_t pin) {
  const Recovery &r = recovery[pin];
  Serial.print(pin == 0 ? F("  D0") : F("  D1"));
  Serial.print(F(" pulled to 0: still at 1 "));
  Serial.print(r.stuckHigh);
  Serial.print(F("/20; released: not back "));
  Serial.print(r.never);
  Serial.print(F("/20"));
  if (r.never < 20) {
    Serial.print(F(", back in "));
    Serial.print(r.minNs);
    Serial.print(F(" to "));
    Serial.print(r.maxNs);
    Serial.print(F(" ns"));
  }
  Serial.println();
}

static void printLines() {
  Serial.print(swapped ? F("[SWAPPED: RX D1, TX D0] ") : F("[RX D0, TX D1] "));
  Serial.print(F("DIMMER UART (read only). Lines at start, no pull-up: D0 at 1 "));
  Serial.print(highD0);
  Serial.print(F(" %, D1 at 1 "));
  Serial.print(highD1);
  Serial.print(F(" % | with the pull-ups: D0 "));
  Serial.print(pulledD0);
  Serial.print(F(", D1 "));
  Serial.println(pulledD1);
  if (pulledD0 && pulledD1) {
    printRecovery(0);
    printRecovery(1);
  }
}

// The lines, the UART being off; true if the UART can be started
static bool linesOk() {
  pinMode(0, INPUT);
  pinMode(1, INPUT);
  delay(100);
  uint16_t high0 = 0, high1 = 0;
  for (uint16_t i = 0; i < 1000; i++) {
    high0 += digitalRead(0);
    high1 += digitalRead(1);
    delayMicroseconds(200);
  }
  highD0 = high0 / 10;
  highD1 = high1 / 10;
  pinMode(0, INPUT_PULLUP);
  pinMode(1, INPUT_PULLUP);
  delay(5);
  pulledD0 = digitalRead(0);
  pulledD1 = digitalRead(1);
  if (!pulledD0 || !pulledD1) {
    return false;
  }
  measureRecovery(0);
  measureRecovery(1);
  return true;
}

// Sends a frame, waits 40 ms and gives the bytes of the answer; "printing": the USB is written meanwhile (as the first version did)
static uint8_t exchange(const uint8_t *frame, uint8_t length, uint8_t *answer, uint8_t size, bool printing) {
  while (port->available()) {
    port->read();
  }
  port->write(frame, length);
  port->flush();
  if (printing) {
    Serial.print(millis() / 1000);
    Serial.print(F(" s  request: "));
  }
  uint8_t count = 0;
  const uint32_t start = millis();
  while (millis() - start < 40) {
    if (port->available()) {
      const uint8_t b = port->read();
      if (printing) {
        Serial.print(F("."));
      }
      if (count < size) {
        answer[count++] = b;
      }
    }
  }
  if (printing) {
    Serial.println();
  }
  return count;
}

// A series of 25 requests (frequency and level in turn); false if an echo was received
static bool series(bool printing) {
  static const uint8_t FREQUENCY[] = {0x02, 0x52};
  static const uint8_t LEVEL[] = {0x02, 0x47, 0x00};
  uint8_t complete = 0, shortAnswer = 0, none = 0, other = 0, minF = 255, maxF = 0, minL = 255, maxL = 0;
  for (uint8_t i = 0; i < 25; i++) {
    const bool frequency = i % 2 == 0;
    uint8_t answer[8];
    const uint8_t *frame = frequency ? FREQUENCY : LEVEL;
    const uint8_t length = frequency ? sizeof FREQUENCY : sizeof LEVEL;
    const uint8_t count = exchange(frame, length, answer, sizeof answer, printing);
    if (count == length && memcmp(answer, frame, length) == 0) {
      Serial.println(F("ECHO of what was sent: UART stopped"));
      return false;
    }
    if (count == 2 && answer[0] == 0) {
      complete++;
      if (frequency) {
        minF = min(minF, answer[1]);
        maxF = max(maxF, answer[1]);
      } else {
        minL = min(minL, answer[1]);
        maxL = max(maxL, answer[1]);
      }
    } else if (count == 0) {
      none++;
    } else if (count == 1 && answer[0] == 0) {
      shortAnswer++;
    } else {
      other++;
    }
    delay(160);
  }
  Serial.print(millis() / 1000);
  Serial.print(printing ? F(" s  PRINTING: ") : F(" s  QUIET:    "));
  Serial.print(complete);
  Serial.print(F("/25 complete, second byte missing "));
  Serial.print(shortAnswer);
  Serial.print(F(", none "));
  Serial.print(none);
  Serial.print(F(", other "));
  Serial.print(other);
  Serial.print(F(" | frequency "));
  Serial.print(minF);
  Serial.print(F(" to "));
  Serial.print(maxF);
  Serial.print(F(" Hz, level "));
  Serial.print(minL);
  Serial.print(F(" to "));
  Serial.print(maxL);
  Serial.println(F(" %"));
  delay(200);   // the report leaves the USB before the next series
  return true;
}

void setup() {
  Serial.begin(115200);
  delay(5000);   // the module measures the mains first
}

void loop() {
  static bool printing = false;
  if (!uartOn) {
    if (!linesOk()) {
      printLines();
      Serial.println(F("  A LINE STAYS AT 0 WITH ITS PULL-UP: UART not started"));
      delay(3000);
      return;
    }
    const bool d0Fast = recovery[0].never < 20 && recovery[0].maxNs < FAST_NS;
    const bool d1Fast = recovery[1].never < 20 && recovery[1].maxNs < FAST_NS;
    swapped = d1Fast && !d0Fast;
    if (swapped) {
      const int result = swappedSerial.begin(115200);
      port = &swappedSerial;
      Serial.print(F("THE WIRES LOOK SWAPPED: software serial, RX D1, TX D0 (begin: "));
      Serial.print(result);
      Serial.println(F(")"));
    } else {
      Serial1.begin(115200);
      port = &Serial1;
      Serial.println(F("hardware UART, RX D0, TX D1"));
    }
    delay(50);
    uartOn = true;
    printing = false;
    printLines();
  }
  if (!series(printing)) {
    if (swapped) {
      swappedSerial.end();
    } else {
      Serial1.end();
    }
    uartOn = false;
    pinMode(0, INPUT_PULLUP);
    pinMode(1, INPUT_PULLUP);
    delay(3000);
    return;
  }
  printing = !printing;
}
