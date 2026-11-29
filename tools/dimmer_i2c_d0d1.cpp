// dimmer_i2c_d0d1 (flash the machine again afterwards: pio run -t upload): the pump dimmer (DimmerLink) left on D0 (yellow, TX / SDA) and D1 (blue, RX / SCL): switch from UART
// to I2C, then a SOFTWARE I2C on the same wires (the hardware one of these pins has SDA on D1 and SCL on D0: the wrong way round).
// Open drain only (a line is pulled to 0 or released, never driven to 1), pull-ups of the R4 on (weak: 10 k to 5 V are advised), about
// 15 kHz. The heater (D5) and the valve (A3) are always off, the pump SSR (D4) is on during S only. Commands (USB serial, 115200):
//   U  the frequency is asked in UART (Serial1); after a good answer 02 5B is sent ONCE (the module keeps the mode), the UART is
//      closed at once, then the I2C check
//   I  the I2C check alone, read only: lines, scan, registers (each read twice: a read answers the register asked the time before)
//   S  pump ON 60 s at most at 100 %, valve closed, the frequency read once a second (each read = 4 short transactions). Not started
//      unless the module is ready, at 45 to 65 Hz, and confirms 100 %. The SSR goes off at the 3rd bad read in a row, or at ANY
//      character received. SDA held at 0 before a transaction: 9 clocks and a stop are sent (counted: "recoveries").
//   F  the same as S with 20 reads a second (period 50 ms, never two reads to catch up a late one); the SSR goes off at the 10th bad
//      read in a row. One line per second, the real rate at the end.
//   R  pump ON 60 s, valve closed, the level written every 50 ms, from 50 to 100 % and back by steps of 5 %; every 10th write the
//      level is read back. The SSR goes off at the 10th failure in a row (write not acknowledged, or a read back far from the level).
// Watchdog: 4 s without a refresh = restart, the SSR opens (pins released).
#include <Arduino.h>
#include <WDT.h>

static const uint8_t PIN_PUMP_SSR = 4;
static const uint32_t RUN_MS = 60000UL;
static const uint8_t ADDRESS = 0x50;
static uint16_t recoveries = 0;
static const uint16_t SDA_MASK = 1u << 1;   // D0 = P301
static const uint16_t SCL_MASK = 1u << 2;   // D1 = P302
static const uint32_t HALF_US = 30;
static bool stuck = false;                  // SCL did not come back to 1 (no pull-up, or held by the module)

static void pause(uint32_t ms) {
  const uint32_t start = millis();
  while (millis() - start < ms) {
    WDT.refresh();
  }
}

// ---------- Software I2C ----------
static void low(uint16_t mask) { R_PORT3->PDR |= mask; }
static void release(uint16_t mask) { R_PORT3->PDR &= (uint16_t)~mask; }
static bool isHigh(uint16_t mask) { return R_PORT3->PIDR & mask; }
static void half() { delayMicroseconds(HALF_US); }

static void i2cBegin() {
  pinMode(0, INPUT_PULLUP);
  pinMode(1, INPUT_PULLUP);
  R_PORT3->PODR &= (uint16_t)~(SDA_MASK | SCL_MASK);   // an output of these pins is a 0
  delay(5);
}

// SCL released: waits for it to be at 1 (the module may hold it), 3 ms at most
static void clockUp() {
  release(SCL_MASK);
  if (stuck) return;   // this transaction has already failed: no more waiting
  const uint32_t start = micros();
  while (!isHigh(SCL_MASK)) {
    if (micros() - start > 3000) {
      stuck = true;
      return;
    }
  }
  half();
}

static void i2cStart() {
  release(SDA_MASK);
  release(SCL_MASK);
  half();
  if (!isHigh(SDA_MASK)) {
    // the module holds SDA (a clock lost in the middle of a byte): clocks until it lets it go, then a stop
    recoveries++;
    for (uint8_t i = 0; i < 9 && !isHigh(SDA_MASK); i++) {
      low(SCL_MASK);
      half();
      clockUp();
    }
    low(SCL_MASK);
    half();
    low(SDA_MASK);
    half();
    clockUp();
    release(SDA_MASK);
    half();
  }
  clockUp();
  low(SDA_MASK);
  half();
  low(SCL_MASK);
  half();
}

static void i2cStop() {
  low(SDA_MASK);
  half();
  clockUp();
  release(SDA_MASK);
  half();
}

// Returns true if the byte was acknowledged
static bool i2cWrite(uint8_t value) {
  for (uint8_t i = 0; i < 8; i++) {
    if (value & 0x80) release(SDA_MASK); else low(SDA_MASK);
    value <<= 1;
    half();
    clockUp();
    low(SCL_MASK);
  }
  release(SDA_MASK);
  half();
  clockUp();
  const bool ack = !isHigh(SDA_MASK);
  low(SCL_MASK);
  half();
  return ack && !stuck;
}

// One byte, not acknowledged (the last one)
static uint8_t i2cRead() {
  uint8_t value = 0;
  release(SDA_MASK);
  for (uint8_t i = 0; i < 8; i++) {
    half();
    clockUp();
    value = (value << 1) | (isHigh(SDA_MASK) ? 1 : 0);
    low(SCL_MASK);
  }
  release(SDA_MASK);   // NACK
  half();
  clockUp();
  low(SCL_MASK);
  half();
  return value;
}

static int readRegister(uint8_t reg) {
  int value = -1;
  for (uint8_t pass = 0; pass < 2; pass++) {
    stuck = false;
    i2cStart();
    bool ok = i2cWrite(ADDRESS << 1) && i2cWrite(reg);
    i2cStop();
    if (!ok) return -1;
    delay(2);
    i2cStart();
    ok = i2cWrite((ADDRESS << 1) | 1);
    value = ok ? i2cRead() : -1;
    i2cStop();
    if (!ok || stuck) return -1;
    delay(2);
  }
  return value;
}

// The level, written once then read back (3 tries); only with the SSR off
static bool setLevel(uint8_t level) {
  for (uint8_t i = 0; i < 3; i++) {
    stuck = false;
    i2cStart();
    const bool ok = i2cWrite(ADDRESS << 1) && i2cWrite(0x10) && i2cWrite(level);
    i2cStop();
    pause(150);
    if (ok) {
      const int back = readRegister(0x10);
      if (back >= 0 && abs(back - (int)level) <= 1) return true;
    }
    pause(250);
  }
  return false;
}

static bool writeLevel(uint8_t level) {
  stuck = false;
  i2cStart();
  const bool ok = i2cWrite(ADDRESS << 1) && i2cWrite(0x10) && i2cWrite(level);
  i2cStop();
  return ok && !stuck;
}

static void ramp() {
  Serial.println(F("R: I2C ON D0 / D1, PUMP 60 s, VALVE CLOSED, LEVEL 50 <-> 100 % EVERY 50 ms"));
  i2cBegin();
  recoveries = 0;
  const int status = readRegister(0x00);
  const int before = readRegister(0x20);
  Serial.print(F("  status "));
  Serial.print(status);
  Serial.print(F(", frequency "));
  Serial.println(before);
  if (status < 0 || !(status & 1) || before < 45 || before > 65) {
    Serial.println(F("END: the module is not ready, test not started"));
    return;
  }
  if (!setLevel(50)) {
    setLevel(0);
    Serial.println(F("END: level 50 not confirmed, test not started"));
    return;
  }
  Serial.println(F("  level 50 % confirmed, pump in 1 s"));
  pause(1000);
  while (Serial.available()) Serial.read();
  const uint32_t start = millis();
  digitalWrite(PIN_PUMP_SSR, HIGH);
  uint32_t nextAt = start + 50;
  uint32_t lineAt = start + 1000;
  uint8_t level = 50;
  int8_t direction = 5;
  uint16_t writes = 0, writeFails = 0, checks = 0, checkFails = 0, linesWrites = 0, lineFails = 0;
  uint8_t missed = 0, longest = 0;
  int lastBack = -1;
  const __FlashStringHelper *why = F("60 s done");
  while (millis() - start < RUN_MS) {
    WDT.refresh();
    if (Serial.available()) {
      why = F("stopped by a character");
      break;
    }
    if ((int32_t)(millis() - nextAt) >= 0) {
      nextAt += 50;
      if ((int32_t)(millis() - nextAt) >= 0) nextAt = millis() + 50;   // late: no burst
      level += direction;
      if (level >= 100) { level = 100; direction = -5; }
      if (level <= 50) { level = 50; direction = 5; }
      bool ok = writeLevel(level);
      writes++;
      linesWrites++;
      if (!ok) {
        writeFails++;
        lineFails++;
      } else if (writes % 10 == 0) {
        delay(2);
        lastBack = readRegister(0x10);
        checks++;
        if (lastBack < 0 || abs(lastBack - (int)level) > 2) {
          ok = false;
          checkFails++;
          lineFails++;
        }
      }
      missed = ok ? 0 : missed + 1;
      if (missed > longest) longest = missed;
      if (missed >= 10) {
        why = F("10 FAILURES IN A ROW");
        break;
      }
    }
    if ((int32_t)(millis() - lineAt) >= 0) {
      lineAt += 1000;
      Serial.print(F("  "));
      Serial.print((millis() - start) / 1000);
      Serial.print(F(" s writes "));
      Serial.print(linesWrites);
      Serial.print(F(" failures "));
      Serial.print(lineFails);
      Serial.print(F(", level now "));
      Serial.print(level);
      Serial.print(F(", last read back "));
      Serial.print(lastBack);
      Serial.print(F(", recoveries "));
      Serial.println(recoveries);
      linesWrites = lineFails = 0;
    }
  }
  digitalWrite(PIN_PUMP_SSR, LOW);
  const uint32_t ranMs = millis() - start;
  while (Serial.available()) Serial.read();
  release(SDA_MASK);
  release(SCL_MASK);
  Serial.println(F("  SSR OFF"));
  pause(1500);
  const bool zero = setLevel(0);
  const int statusAfter = readRegister(0x00);
  const int after = readRegister(0x20);
  Serial.print(F("  writes "));
  Serial.print(writes);
  Serial.print(F(" (not acknowledged "));
  Serial.print(writeFails);
  Serial.print(F("), read backs "));
  Serial.print(checks);
  Serial.print(F(" (wrong "));
  Serial.print(checkFails);
  Serial.print(F("), longest run of failures "));
  Serial.print(longest);
  Serial.print(F(", rate "));
  Serial.print(writes * 1000.0f / ranMs, 1);
  Serial.println(F(" writes/s"));
  Serial.print(F("END: "));
  Serial.print(why);
  Serial.print(F(", pump on "));
  Serial.print(ranMs / 1000);
  Serial.print(F(" s, recoveries "));
  Serial.print(recoveries);
  Serial.print(F(" | afterwards: level 0 "));
  Serial.print(zero ? F("confirmed") : F("NOT CONFIRMED"));
  Serial.print(F(", status "));
  Serial.print(statusAfter);
  Serial.print(F(", frequency "));
  Serial.println(after);
}

// ---------- Commands ----------
static void pump(uint32_t periodMs, uint8_t maxBad) {
  Serial.print(F("I2C ON D0 / D1, PUMP 60 s AT 100 %, VALVE CLOSED, one read every "));
  Serial.print(periodMs);
  Serial.println(F(" ms"));
  i2cBegin();
  recoveries = 0;
  const int status = readRegister(0x00);
  const int before = readRegister(0x20);
  Serial.print(F("  status "));
  Serial.print(status);
  Serial.print(F(", frequency "));
  Serial.println(before);
  if (status < 0 || !(status & 1) || before < 45 || before > 65) {
    Serial.println(F("END: the module is not ready, test not started"));
    return;
  }
  if (!setLevel(100)) {
    setLevel(0);
    Serial.println(F("END: level 100 not confirmed, test not started"));
    return;
  }
  Serial.println(F("  level 100 % confirmed, pump in 1 s"));
  pause(1000);
  while (Serial.available()) Serial.read();   // a newline after the letter is not a stop
  const uint32_t start = millis();
  digitalWrite(PIN_PUMP_SSR, HIGH);
  uint32_t nextAt = start + periodMs;
  uint32_t lineAt = start + 1000;
  uint8_t missed = 0, longest = 0;
  uint16_t good = 0, bad = 0, goodLine = 0, badLine = 0;
  uint32_t slowestUs = 0;
  int last = -1;
  const __FlashStringHelper *why = F("60 s done");
  while (millis() - start < RUN_MS) {
    WDT.refresh();
    if (Serial.available()) {
      why = F("stopped by a character");
      break;
    }
    if ((int32_t)(millis() - nextAt) >= 0) {
      nextAt += periodMs;
      if ((int32_t)(millis() - nextAt) >= 0) nextAt = millis() + periodMs;   // late: no burst
      const uint32_t t0 = micros();
      last = readRegister(0x20);
      const uint32_t took = micros() - t0;
      if (took > slowestUs) slowestUs = took;
      if (last >= 45 && last <= 65) {
        good++;
        goodLine++;
        missed = 0;
      } else {
        bad++;
        badLine++;
        missed++;
        if (missed > longest) longest = missed;
      }
      if (missed >= maxBad) {
        why = F("TOO MANY BAD READS IN A ROW");
        break;
      }
    }
    if ((int32_t)(millis() - lineAt) >= 0) {
      lineAt += 1000;
      Serial.print(F("  "));
      Serial.print((millis() - start) / 1000);
      Serial.print(F(" s good "));
      Serial.print(goodLine);
      Serial.print(F(" bad "));
      Serial.print(badLine);
      Serial.print(F(", last "));
      Serial.print(last);
      Serial.print(F(", recoveries "));
      Serial.println(recoveries);
      goodLine = badLine = 0;
    }
  }
  digitalWrite(PIN_PUMP_SSR, LOW);
  const uint32_t ranMs = millis() - start;
  while (Serial.available()) Serial.read();
  release(SDA_MASK);
  release(SCL_MASK);
  pause(5);
  Serial.print(F("  SSR OFF, lines released: SDA "));
  Serial.print(isHigh(SDA_MASK));
  Serial.print(F(", SCL "));
  Serial.println(isHigh(SCL_MASK));
  Serial.print(F("  real rate: "));
  Serial.print((good + bad) * 1000.0f / ranMs, 1);
  Serial.print(F(" reads/s, slowest read "));
  Serial.print(slowestUs / 1000.0f, 1);
  Serial.print(F(" ms, longest run of bad reads "));
  Serial.println(longest);
  pause(1500);
  const bool zero = setLevel(0);
  const int statusAfter = readRegister(0x00);
  const int after = readRegister(0x20);
  Serial.print(F("END: "));
  Serial.print(why);
  Serial.print(F(", pump on "));
  Serial.print(ranMs / 1000);
  Serial.print(F(" s, reads good "));
  Serial.print(good);
  Serial.print(F(" bad "));
  Serial.print(bad);
  Serial.print(F(", recoveries "));
  Serial.print(recoveries);
  Serial.print(F(" | afterwards: level 0 "));
  Serial.print(zero ? F("confirmed") : F("NOT CONFIRMED"));
  Serial.print(F(", status "));
  Serial.print(statusAfter);
  Serial.print(F(", frequency "));
  Serial.println(after);
}

static void checkI2c() {
  i2cBegin();
  Serial.print(F("I2C on D0 (SDA) / D1 (SCL), read only. Lines with the pull-ups of the R4: SDA "));
  Serial.print(isHigh(SDA_MASK));
  Serial.print(F(", SCL "));
  Serial.println(isHigh(SCL_MASK));
  if (!isHigh(SDA_MASK) || !isHigh(SCL_MASK)) {
    Serial.println(F("END: a line stays at 0: the pull-ups of the R4 are too weak (add 10 k to 5 V), nothing sent in I2C"));
    return;
  }
  Serial.print(F("  bus:"));
  uint8_t found = 0;
  for (uint8_t address = 0x08; address < 0x78; address++) {
    stuck = false;
    i2cStart();
    const bool ack = i2cWrite(address << 1);
    i2cStop();
    if (stuck) {
      release(SDA_MASK | SCL_MASK);
      Serial.println();
      Serial.println(F("END: SCL does not come back to 1 (pull-up too weak, or held by the module)"));
      return;
    }
    if (ack) {
      Serial.print(F(" 0x"));
      Serial.print(address, HEX);
      found++;
    }
  }
  Serial.println(found ? F("") : F(" nothing"));

  static const uint8_t REGS[] = {0x00, 0x02, 0x03, 0x10, 0x11, 0x20, 0x23};
  static const char *const NAMES[] = {"status", "error", "version", "level", "curve", "frequency", "calibration"};
  for (uint8_t i = 0; i < sizeof REGS; i++) {
    const int value = readRegister(REGS[i]);
    Serial.print(i ? F(", ") : F("  "));
    Serial.print(NAMES[i]);
    Serial.print(F(" "));
    Serial.print(value);
  }
  Serial.println();
  uint8_t good = 0;
  for (uint8_t i = 0; i < 20; i++) {
    const int f = readRegister(0x20);
    good += f >= 45 && f <= 65;
    pause(250);
  }
  release(SDA_MASK | SCL_MASK);
  Serial.print(F("END: I2C good frequency "));
  Serial.print(good);
  Serial.println(F("/20 reads"));
}

static void switchToI2c() {
  Serial.println(F("U: UART TO I2C ON D0 / D1, PUMP OFF"));
  Serial1.begin(115200);
  pause(300);
  bool answered = false;
  for (uint8_t attempt = 0; attempt < 5 && !answered; attempt++) {
    static const uint8_t FREQUENCY[] = {0x02, 0x52};
    while (Serial1.available()) Serial1.read();
    Serial1.write(FREQUENCY, sizeof FREQUENCY);
    uint8_t got[2] = {0xFF, 0xFF};
    uint8_t count = 0;
    const uint32_t start = millis();
    while (millis() - start < 150) {
      if (Serial1.available()) {
        const uint8_t b = Serial1.read();
        if (count < 2) got[count] = b;
        count++;
      }
    }
    answered = count == 2 && got[0] == 0 && got[1] >= 45 && got[1] <= 65;
    Serial.print(F("  02 52: "));
    Serial.print(count);
    Serial.print(F(" bytes, frequency "));
    Serial.println(answered ? (int)got[1] : -1);
    pause(300);
  }
  if (!answered) {
    Serial1.end();
    pinMode(0, INPUT_PULLUP);
    pinMode(1, INPUT_PULLUP);
    Serial.println(F("END: no good UART answer, 02 5B NOT sent (already in I2C? try I)"));
    return;
  }
  static const uint8_t SWITCH_I2C[] = {0x02, 0x5B};
  Serial1.write(SWITCH_I2C, sizeof SWITCH_I2C);
  Serial1.flush();
  delay(2);
  Serial1.end();
  i2cBegin();   // D1 is no longer driven: the lines are the open-drain I2C of the module
  Serial.println(F("  02 5B sent once, UART closed"));
  pause(1000);
  checkI2c();
}

void setup() {
  const uint8_t outputs[] = {4, 5, A3};   // pump SSR, heater, valve: off
  for (uint8_t pin : outputs) {
    digitalWrite(pin, LOW);
    pinMode(pin, OUTPUT);
    digitalWrite(pin, LOW);
  }
  pinMode(0, INPUT_PULLUP);
  pinMode(1, INPUT_PULLUP);
  Serial.begin(115200);
  delay(2000);
  WDT.begin(4000);
}

void loop() {
  static uint32_t last = 0;
  WDT.refresh();
  if (Serial.available()) {
    switch (Serial.read()) {
      case 'U': switchToI2c(); break;
      case 'I': checkI2c(); break;
      case 'S': pump(1000, 3); break;
      case 'F': pump(50, 10); break;
      case 'R': ramp(); break;
      default: break;
    }
  }
  if (millis() - last >= 3000) {
    last = millis();
    Serial.println(F("idle, all off, nothing sent (U: UART to I2C then check, I: I2C check, S: PUMP 60 s + 1 read/s, F: PUMP 60 s + 20 reads/s, R: PUMP 60 s, level 50-100 % every 50 ms)"));
  }
}
