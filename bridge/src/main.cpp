// Timemore Dot on the serial line: connects to the scale over Bluetooth LE and prints what it reports.
// Open the serial monitor (115200 baud, USB): one line per change of the weight, and a line every second otherwise.
// One-letter commands typed in the monitor: t tare, s start the timer, x stop it, r reset it, b battery, o power off, f forget the
// pairing keys, h help. Add -DCSV_OUTPUT=1 to the build flags for "milliseconds,grams,grams per second,timer,battery" lines.

#include <Arduino.h>
#include <TimemoreDot.h>

#ifndef CSV_OUTPUT
#define CSV_OUTPUT 0
#endif

static TimemoreDot dot;

static void printHelp() {
  Serial.println(F("Commands: t tare | s start timer | x stop timer | r reset timer | b battery | o power off | f forget pairing | v list nearby Bluetooth devices | h help"));
}

static void printReading(const TimemoreDot::Reading &r) {
  const int battery = dot.batteryPercent();
#if CSV_OUTPUT
  Serial.printf("%lu,%.1f,%.1f,%u,%d\n", (unsigned long)r.timestampMs, r.grams, r.gramsPerSecond, (unsigned)r.timerSeconds, battery);
#else
  Serial.printf("[%8.3f s] %8.1f g | flow %6.1f g/s | timer %4u s | battery ", r.timestampMs / 1000.0f, r.grams, r.gramsPerSecond, (unsigned)r.timerSeconds);
  if (battery >= 0) {
    Serial.printf("%d %%\n", battery);
  } else {
    Serial.println(F("?"));
  }
#endif
}

static void handleCommand(char c) {
  switch (c) {
    case 't': Serial.println(dot.tare() ? F("Tare sent") : F("Tare failed (not connected?)")); break;
    case 's': Serial.println(dot.startTimer() ? F("Timer started") : F("Failed (not connected?)")); break;
    case 'x': Serial.println(dot.stopTimer() ? F("Timer stopped") : F("Failed (not connected?)")); break;
    case 'r': Serial.println(dot.resetTimer() ? F("Timer reset") : F("Failed (not connected?)")); break;
    case 'b': Serial.println(dot.requestBattery() ? F("Battery requested") : F("Failed (not connected?)")); break;
    case 'o': Serial.println(dot.powerOff() ? F("Power off sent") : F("Failed (not connected?)")); break;
    case 'f': dot.forgetBonds(); break;
    case 'v': {
      static bool scanLog = false;
      scanLog = !scanLog;
      dot.setScanLog(scanLog);
      Serial.println(scanLog ? F("Listing the Bluetooth devices that are seen (v again to stop)") : F("Device list off"));
      break;
    }
    case 'h': case '?': printHelp(); break;
    default: break;   // newlines and anything else
  }
}

void setup() {
  Serial.begin(115200);
  const uint32_t start = millis();
  while (!Serial && millis() - start < 3000) {   // USB serial: give the monitor a moment to open, but run without it too
    delay(10);
  }
  Serial.println();
  Serial.println(F("Timemore Dot over Bluetooth LE"));
  printHelp();
  dot.setLog(&Serial);
  dot.begin();   // dot.begin("aa:bb:cc:dd:ee:ff") to use one given scale
#if CSV_OUTPUT
  Serial.println(F("milliseconds,grams,grams_per_second,timer_seconds,battery_percent"));
#endif
}

void loop() {
  dot.update();

  static float lastGrams = NAN;
  static uint32_t lastPrintMs = 0;
  TimemoreDot::Reading reading;
  if (dot.takeReading(reading)) {
    const uint32_t now = millis();
    if (reading.grams != lastGrams || now - lastPrintMs >= 1000) {
      printReading(reading);
      lastGrams = reading.grams;
      lastPrintMs = now;
    }
  }


  // Not connected: say what it is waiting for, so a monitor opened later still shows the state
  static uint32_t lastStatusMs = 0;
  if (!dot.isConnected() && millis() - lastStatusMs >= 5000) {
    lastStatusMs = millis();
#if !CSV_OUTPUT
    Serial.printf("[%8.3f s] waiting for the scale (%s, %lu advertisements seen): switch it on, and close the app on the phone\n", lastStatusMs / 1000.0f, TimemoreDot::stateName(dot.state()), (unsigned long)dot.advertisementsSeen());
#endif
  }

  while (Serial.available()) {
    handleCommand((char)Serial.read());
  }
}
