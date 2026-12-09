// dimmer_i2c_hw (flash the machine again afterwards: pio run -t upload): the pump dimmer (DimmerLink) through the HARDWARE I2C of D0
// (SCL, blue) and D1 (SDA, yellow): the simple I2C of SCI2, 100 kHz, with the Wire class of the core. The heater (D5), the valve (A3)
// stay off, the pump SSR (D4) is on during P and Q only. Commands (USB serial, 115200):
//   0..3  which lines are open drain (bit 0 SDA, bit 1 SCL), the bus opened again
//   a..e  clock: about 100, 50, 25, 10, 6 kHz
//   L  levels of the lines, 9 clocks to free them, then the bus is opened again
//   R  software reset of the module
//   V  levels written and read back, SSR off
//   P  PUMP 2 s at 50 %, reads only; Q  PUMP 2 s, the level changed every 200 ms and read back
//   I  scan and registers, read only (each register read twice: a read answers the register asked the time before)
//   F  1000 reads of the version and curve registers in turn
//   W  200 writes of the level (20 % and 0 % in turn, the SSR off), each read back; the level is left at 0
#include <Arduino.h>
#include <Wire.h>
#include <WDT.h>

static const uint8_t ADDRESS = 0x50;
static TwoWire bus(0, 1);   // SCL = D0, SDA = D1

static uint32_t failures = 0;    // transactions not completed
static uint32_t longestUs = 0;   // the longest completed or failed transaction

static void note(uint32_t start, bool ok) {
  const uint32_t us = micros() - start;
  if (us > longestUs) longestUs = us;
  if (!ok) failures++;
  WDT.refresh();
}

static bool send(const uint8_t *data, uint8_t length) {
  const uint32_t start = micros();
  bus.beginTransmission(ADDRESS);
  if (length) bus.write(data, length);
  const bool ok = bus.endTransmission() == 0;
  note(start, ok);
  return ok;
}

static int receive() {
  const uint32_t start = micros();
  const bool ok = bus.requestFrom(ADDRESS, (size_t)1) == 1;
  note(start, ok);
  return ok ? bus.read() : -1;
}

// -1: not answered
static int readRegister(uint8_t reg) {
  int value = -1;
  for (uint8_t pass = 0; pass < 2; pass++) {
    if (!send(&reg, 1)) return -1;
    delay(2);
    value = receive();
    delay(2);
  }
  return value;
}

static void summary(uint32_t startMs) {
  Serial.print(F("  failed transactions "));
  Serial.print(failures);
  Serial.print(F(", longest transaction "));
  Serial.print(longestUs);
  Serial.print(F(" us, total "));
  Serial.print(millis() - startMs);
  Serial.println(F(" ms"));
}

static void check() {
  Serial.print(F("I: hardware I2C, SCL D0 / SDA D1, 100 kHz. Scan:"));
  for (uint8_t address = 0x08; address < 0x78; address++) {
    bus.beginTransmission(address);
    if (bus.endTransmission() == 0) {
      Serial.print(F(" 0x"));
      Serial.print(address, HEX);
    }
    WDT.refresh();
  }
  Serial.print(F("  (BRR "));
  Serial.print(R_SCI2->BRR);
  Serial.println(F(")"));
  const uint8_t registers[] = {0x00, 0x01, 0x02, 0x03, 0x10, 0x11, 0x20, 0x23};
  for (uint8_t reg : registers) {
    Serial.print(F("  reg 0x"));
    Serial.print(reg, HEX);
    Serial.print(F(" = "));
    Serial.println(readRegister(reg));
  }
}

// 1000 reads of the version and of the curve in turn: two different values (1 and 255), so that a stuck line cannot pass
static void frequencyReads() {
  const int version = readRegister(0x03);
  const int curve = readRegister(0x11);
  uint32_t good = 0, different = 0;
  for (uint16_t i = 0; i < 1000; i++) {
    const int value = readRegister((i & 1) ? 0x11 : 0x03);
    if (value < 0) continue;
    if (value == ((i & 1) ? curve : version)) good++; else different++;
  }
  Serial.print(F("F: version "));
  Serial.print(version);
  Serial.print(F(", curve "));
  Serial.print(curve);
  Serial.print(F(", same "));
  Serial.print(good);
  Serial.print(F("/1000, different "));
  Serial.println(different);
}

static void levelWrites() {
  uint32_t acknowledged = 0, same = 0;
  int lastRead = -1;
  for (uint16_t i = 0; i < 200; i++) {
    const uint8_t frame[2] = {0x10, (uint8_t)((i & 1) ? 0 : 20)};
    if (send(frame, 2)) acknowledged++;
    delay(150);   // the same wait as the firmware before a read back
    lastRead = readRegister(0x10);
    if (lastRead >= 0 && abs(lastRead - (int)frame[1]) <= 2) same++;
  }
  const uint8_t zero[2] = {0x10, 0};
  send(zero, 2);
  Serial.print(F("W: acknowledged "));
  Serial.print(acknowledged);
  Serial.print(F("/200, read back as written "));
  Serial.print(same);
  Serial.print(F("/200, last read "));
  Serial.println(lastRead);
}

// The levels of the two lines (PIDR is readable in any mode of the pin)
static void printLines(const __FlashStringHelper *when) {
  Serial.print(when);
  Serial.print(F(": SDA "));
  Serial.print((R_PORT3->PIDR >> 2) & 1);
  Serial.print(F(", SCL "));
  Serial.println((R_PORT3->PIDR >> 1) & 1);
}

// Which lines are open drain (digits 0 to 3): bit 0 = SDA, bit 1 = SCL. 0 = as the core leaves them: both push-pull.
static uint8_t openDrain = 3;
// Bit rate register of SCI2 (letters a to e): 14 = the 100 kHz of the core, a larger value is slower in proportion
static uint8_t brr = 14;

static void openBus() {
  bus.begin();
  bus.setClock(100000);
  bus.setWireTimeout(5000);
  R_SCI2->BRR = brr;   // the peripheral is idle here
  const uint32_t config = IOPORT_CFG_PERIPHERAL_PIN | IOPORT_PERIPHERAL_SCI0_2_4_6_8 | IOPORT_CFG_PULLUP_ENABLE;
  if (openDrain & 1) R_IOPORT_PinCfg(&g_ioport_ctrl, BSP_IO_PORT_03_PIN_02, config | IOPORT_CFG_NMOS_ENABLE);   // SDA = D1
  if (openDrain & 2) R_IOPORT_PinCfg(&g_ioport_ctrl, BSP_IO_PORT_03_PIN_01, config | IOPORT_CFG_NMOS_ENABLE);   // SCL = D0
}

// L: the lines released (inputs with pull-up), 9 clocks and a stop to free a module in the middle of a byte
static void recover() {
  bus.end();
  pinMode(0, INPUT_PULLUP);
  pinMode(1, INPUT_PULLUP);
  delay(5);
  printLines(F("L: released"));
  for (uint8_t i = 0; i < 9; i++) {
    digitalWrite(0, LOW); pinMode(0, OUTPUT); delayMicroseconds(30);
    pinMode(0, INPUT_PULLUP); delayMicroseconds(30);
  }
  digitalWrite(1, LOW); pinMode(1, OUTPUT); delayMicroseconds(30);
  pinMode(1, INPUT_PULLUP); delayMicroseconds(30);
  printLines(F("  after 9 clocks and a stop"));
  openBus();
  delay(5);
  printLines(F("  hardware I2C open"));
}

static bool writeRegister(uint8_t reg, uint8_t value) {
  const uint8_t frame[2] = {reg, value};
  return send(frame, 2);
}

static void printState() {
  const uint8_t registers[] = {0x00, 0x02, 0x10, 0x20, 0x23};
  Serial.print(F("  status/error/level/Hz/calibration:"));
  for (uint8_t reg : registers) {
    Serial.print(' ');
    Serial.print(readRegister(reg));
  }
  Serial.println();
}

// R: software reset of the module (it measures the mains again), the state before and after
static void resetModule() {
  Serial.println(F("R: reset of the module"));
  printState();
  Serial.print(F("  reset acknowledged "));
  Serial.println(writeRegister(0x01, 0x01));
  for (uint8_t i = 0; i < 50; i++) { delay(100); WDT.refresh(); }
  printState();
}

static bool isReady() {
  const int hz = readRegister(0x20);
  return hz >= 45 && hz <= 65;
}

static bool confirmLevel(uint8_t level) {
  if (!writeRegister(0x10, level)) return false;
  delay(150);
  const int back = readRegister(0x10);
  return back >= 0 && abs(back - (int)level) <= 2;
}

// V: levels written and read back, the pump SSR off
static void verifyLevels() {
  const uint8_t levels[] = {0, 25, 50, 80, 100, 0};
  Serial.println(F("V: level written -> read back, SSR off"));
  for (uint8_t level : levels) {
    writeRegister(0x10, level);
    delay(150);
    Serial.print(F("  "));
    Serial.print(level);
    Serial.print(F(" -> "));
    Serial.println(readRegister(0x10));
    WDT.refresh();
  }
}

// P: the pump for PUMP_MS at 50 %, reads only. Q: the same, the level changed every 200 ms between 50 and 80 % and read back.
// The SSR goes off after PUMP_MS, at the 3rd bad operation in a row, or at any character received.
static const uint32_t PUMP_MS = 2000;

static void pumpRun(bool writes) {
  Serial.println(writes ? F("Q: PUMP 2 s, level 50 / 80 % every 200 ms, read back") : F("P: PUMP 2 s at 50 %, reads only"));
  if (!isReady() || !confirmLevel(50)) {
    Serial.println(F("END: the dimmer is not ready, or 50 % not confirmed: the pump was NOT started"));
    printState();
    return;
  }
  failures = 0;
  longestUs = 0;
  uint32_t good = 0, bad = 0, levelsOk = 0, levelsBad = 0, writeCount = 0;
  uint8_t inRow = 0, level = 50;
  bool checked = true;
  uint32_t writtenAt = millis();
  digitalWrite(4, HIGH);
  const uint32_t start = millis();
  while (millis() - start < PUMP_MS && inRow < 3 && !Serial.available()) {
    WDT.refresh();
    bool ok;
    if (writes && checked && millis() - writtenAt >= 200) {
      level = level == 50 ? 80 : 50;
      ok = writeRegister(0x10, level);
      writtenAt = millis();
      checked = false;
      writeCount++;
    } else if (writes && !checked && millis() - writtenAt >= 150) {
      const int back = readRegister(0x10);
      ok = back >= 0;
      if (ok && abs(back - (int)level) <= 2) levelsOk++; else levelsBad++;
      checked = true;
    } else {
      ok = readRegister(0x03) == 1;
    }
    if (ok) { good++; inRow = 0; } else { bad++; inRow++; }
  }
  digitalWrite(4, LOW);
  const uint32_t ranMs = millis() - start;
  while (Serial.available()) Serial.read();
  delay(500);
  Serial.print(F("  SSR OFF after "));
  Serial.print(ranMs);
  Serial.print(F(" ms: good "));
  Serial.print(good);
  Serial.print(F(", bad "));
  Serial.print(bad);
  Serial.print(F(", level writes "));
  Serial.print(writeCount);
  Serial.print(F(", read back right "));
  Serial.print(levelsOk);
  Serial.print(F(", wrong "));
  Serial.println(levelsBad);
  Serial.print(F("  level 0 confirmed "));
  Serial.println(confirmLevel(0));
  printState();
}

void setup() {
  const uint8_t outputs[] = {4, 5, A3};   // pump SSR, heater, valve: off
  for (uint8_t pin : outputs) {
    digitalWrite(pin, LOW);
    pinMode(pin, OUTPUT);
    digitalWrite(pin, LOW);
  }
  Serial.begin(115200);
  delay(1000);
  openBus();
  WDT.begin(4000);
}

void loop() {
  WDT.refresh();
  if (!Serial.available()) return;
  const int command = Serial.read();
  failures = 0;
  longestUs = 0;
  const uint32_t startMs = millis();
  if (command >= '0' && command <= '3') {
    openDrain = command - '0';
    bus.end();
    openBus();
    Serial.print(F("open drain: SDA "));
    Serial.print(openDrain & 1);
    Serial.print(F(", SCL "));
    Serial.println((openDrain >> 1) & 1);
    return;
  }
  if (command >= 'a' && command <= 'e') {
    static const uint8_t VALUES[] = {14, 29, 59, 149, 255};
    brr = VALUES[command - 'a'];
    bus.end();
    openBus();
    Serial.print(F("clock about "));
    Serial.print(1500 / (brr + 1));
    Serial.println(F(" kHz"));
    return;
  }
  switch (command) {
    case 'L': recover(); return;
    case 'R': resetModule(); break;
    case 'V': verifyLevels(); break;
    case 'P': pumpRun(false); break;
    case 'Q': pumpRun(true); break;
    case 'I': check(); break;
    case 'F': frequencyReads(); break;
    case 'W': levelWrites(); break;
    default: return;
  }
  summary(startMs);
}
