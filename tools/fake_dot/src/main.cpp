// A false Timemore Dot (see platformio.ini). It advertises the name and the service of the scale, streams weights to the bridge, then
// goes away in one of several ways, and comes back, for as long as the PC sends the line `k` on the serial line. Without it for
// KEEP_MS, or at once with the line `d`, it disappears: the bridge must find the real scale in the morning.
// The line `m` makes it mute, its link kept: the bridge must leave after 10 s.
// It checks how the bridge lives with links that come and go; it does not prove anything about the timing or the pairing of a real Dot.
#include <Arduino.h>
#include <NimBLEDevice.h>
#include <TimemoreDotProtocol.h>

using namespace timemore_dot;

static const uint32_t KEEP_MS = 90000;
static const uint32_t SAMPLE_MS = 100;
static const uint32_t STATUS_MS = 10000;
static const uint32_t NEVER_FOUND_MS = 180000;   // advertising, and the bridge does not come: said once

// SILENT_THEN_DISCONNECT: the bridge leaves by itself after 10 s since 2026-12-30, then said "left by the bridge", as it should.
// RESTART: the link is lost without a word, as a flat battery
enum End { DISCONNECT, SILENT_THEN_DISCONNECT, RESTART, END_COUNT };
static const char *END_NAMES[] = {"disconnect", "silent 20 s, then disconnect", "restart without a word"};

static NimBLEServer *server = nullptr;
static NimBLECharacteristic *weightCharacteristic = nullptr;
static volatile bool linked = false;
static volatile bool subscribed = false;
static volatile uint16_t linkHandle = 0;
static volatile bool tareAsked = false;
static volatile bool batteryAsked = false;
static volatile bool gramAsked = false;
static volatile uint32_t commands = 0;

static bool kept = false;             // the PC wants the scale to be there
static uint32_t keptMs = 0;
static bool advertising = false;
static uint32_t awaySinceMs = 0, awayMs = 0;
static uint32_t advertisingSinceMs = 0;
static bool neverFoundSaid = false;

static bool inSession = false;
static uint32_t sessionSinceMs = 0, sessionMs = 0, samples = 0, sessions = 0;
static End sessionEnd = DISCONNECT;
static bool mute = false;             // for the rest of this link
static float grams = 0, tareGrams = 0, flow = 0;
static bool ounces = false;

class ServerEvents : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer *, ble_gap_conn_desc *link) override {
    linkHandle = link->conn_handle;
    subscribed = false;
    linked = true;
  }
  void onDisconnect(NimBLEServer *) override {
    linked = false;
    subscribed = false;
  }
};

class WeightEvents : public NimBLECharacteristicCallbacks {
  void onSubscribe(NimBLECharacteristic *, ble_gap_conn_desc *, uint16_t value) override { subscribed = value != 0; }
};

class CommandEvents : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic *characteristic) override {
    const std::string value = characteristic->getValue();
    FrameParser parser;
    parser.feed(reinterpret_cast<const uint8_t *>(value.data()), value.size());
    Frame frame;
    while (parser.next(frame)) {
      commands = commands + 1;
      if (frame.frameClass == CLASS_COMMAND && frame.type == CMD_TARE) {
        tareAsked = true;
      } else if (frame.frameClass == CLASS_COMMAND && frame.type == CMD_UNIT) {
        gramAsked = true;
      } else if (frame.frameClass == CLASS_QUERY && frame.type == QUERY_BATTERY) {
        batteryAsked = true;
      }
    }
  }
};

static void notify(const uint8_t *data, size_t length) {
  weightCharacteristic->setValue(data, length);
  weightCharacteristic->notify();
}

static void sendReport(uint8_t type, const uint8_t *payload, size_t length) {
  uint8_t frame[MAX_FRAME_LENGTH];
  const size_t size = buildFrame(CLASS_REPORT, type, payload, length, frame, sizeof(frame));
  if (size < TRAILER_LENGTH) {
    return;
  }
  frame[size - 1] = frame[size - 2] = 0;   // the Dot leaves its CRC at zero
  const int shape = random(100);
  if (shape < 5) {            // in two packets
    const size_t first = random(1, size);
    notify(frame, first);
    notify(frame + first, size - first);
  } else if (shape < 7) {     // noise before the frame
    const uint8_t noise[] = {0x00, MAGIC_1, 0x13, MAGIC_1, MAGIC_2, 0x01, 0x01, 0xFF, 0xFF};
    notify(noise, sizeof(noise));
    notify(frame, size);
  } else {
    notify(frame, size);
  }
}

static void sendWeight() {
  const int event = random(1000);
  if (event < 5) {
    tareGrams = grams + random(-300, 300);   // something put on the scale, or taken away: negative values too
  } else if (event < 15) {
    flow = random(0, 60) / 10.0f;
  }
  grams += flow * SAMPLE_MS / 1000.0f;
  if (grams > 1500) {
    grams = 0;
  }
  const int32_t weight = (int32_t)lroundf((grams - tareGrams) * 10);
  const int16_t rate = (int16_t)lroundf(flow * 10);
  const uint16_t seconds = (millis() - sessionSinceMs) / 1000;
  const uint8_t overload = event >= 995 ? 1 : 0;
  const uint8_t payload[] = {(uint8_t)(weight >> 24), (uint8_t)(weight >> 16), (uint8_t)(weight >> 8), (uint8_t)weight,
                             (uint8_t)(rate >> 8), (uint8_t)rate, (uint8_t)(seconds >> 8), (uint8_t)seconds, overload};
  sendReport(REPORT_WEIGHT, payload, sizeof(payload));
  samples++;
}

static void leaveFor(uint32_t ms) {
  awaySinceMs = millis();
  awayMs = ms;
}

static void stopAdvertising() {
  if (advertising) {
    NimBLEDevice::getAdvertising()->stop();
    advertising = false;
  }
}

static void go(const char *why) {
  kept = false;
  stopAdvertising();
  if (linked) {
    server->disconnect(linkHandle);
  }
  Serial.println(why);
}

static void readPc() {
  while (Serial.available() > 0) {
    const int asked = Serial.read();
    if (asked == 'd') {
      go("GONE the PC asked for it");
    } else if (asked == 'm' && inSession) {
      mute = true;
      Serial.println("MUTE");
    } else if (asked == 'k') {
      if (!kept) {
        Serial.println("KEPT the scale is there");
        leaveFor(0);
      }
      kept = true;
      keptMs = millis();
    }
  }
  if (kept && millis() - keptMs > KEEP_MS) {
    go("GONE the PC no longer asks for the scale");
  }
}

static void startSession() {
  inSession = true;
  advertising = false;
  sessionSinceMs = millis();
  samples = 0;
  mute = false;
  sessions++;
  grams = tareGrams = flow = 0;
  ounces = false;
  // Mostly short links (their start and their end are what is tried), some as long as a coffee or more
  sessionMs = (random(100) < 75 ? random(3, 40) : random(40, 400)) * 1000UL;
  sessionEnd = (End)random(END_COUNT);
  Serial.printf("LINKED %lu\n", (unsigned long)sessions);
}

static void endSession(const char *why) {
  inSession = false;
  Serial.printf("ENDED %lu after %lu s, %lu samples: %s\n", (unsigned long)sessions, (unsigned long)((millis() - sessionSinceMs) / 1000),
                (unsigned long)samples, why);
}

static void runSession() {
  static uint32_t sampleMs = 0;
  const uint32_t age = millis() - sessionSinceMs;
  if (!linked) {
    endSession(samples == 0 ? "left by the bridge BEFORE ANY SAMPLE" : "left by the bridge");
    leaveFor(1000);
    return;
  }
  if (mute) {
    return;
  }
  if (age >= sessionMs) {
    if (sessionEnd == SILENT_THEN_DISCONNECT && age < sessionMs + 20000) {
      return;
    }
    endSession(END_NAMES[sessionEnd]);
    if (sessionEnd == RESTART) {
      Serial.flush();
      delay(50);
      esp_restart();
    }
    server->disconnect(linkHandle);
    leaveFor(random(100) < 50 ? 0 : random(2, 60) * 1000UL);
    return;
  }
  if (!subscribed || millis() - sampleMs < SAMPLE_MS) {
    return;
  }
  sampleMs = millis();
  if (tareAsked) {
    tareAsked = false;
    tareGrams = grams;
  }
  if (batteryAsked) {
    batteryAsked = false;
    const uint8_t battery[] = {0, (uint8_t)random(5, 101)};
    sendReport(REPORT_BATTERY, battery, sizeof(battery));
  }
  if (gramAsked) {
    gramAsked = false;
    ounces = false;
    const uint8_t unit = UNIT_GRAM;
    sendReport(REPORT_UNIT, &unit, 1);
  } else if (!ounces && random(3000) == 0) {   // the unit changed by hand: the bridge must ask for grams again
    ounces = true;
    const uint8_t unit = UNIT_OUNCE;
    sendReport(REPORT_UNIT, &unit, 1);
  }
  sendWeight();
}

void setup() {
  Serial.begin(115200);
  // Hardly wait for a PC that does not listen. Not 0: the core counts its tries down from this value, so 0 became 2^32 tries and loop()
  // hung for ever once the PC had closed the port, the link still open (2026-12-30)
  Serial.setTxTimeoutMs(20);
  randomSeed(esp_random());
  NimBLEDevice::init("TIMEMORE_Dot_FAKE");
  NimBLEDevice::setSecurityAuth(true, false, true);
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);
  server = NimBLEDevice::createServer();
  server->setCallbacks(new ServerEvents());
  server->advertiseOnDisconnect(false);
  NimBLEService *service = server->createService(NimBLEUUID((uint16_t)0xFFF0));
  weightCharacteristic = service->createCharacteristic(NimBLEUUID((uint16_t)0xFFF1), NIMBLE_PROPERTY::NOTIFY);
  weightCharacteristic->setCallbacks(new WeightEvents());
  service->createCharacteristic(NimBLEUUID((uint16_t)0xFFF2), NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR)->setCallbacks(new CommandEvents());
  service->start();
  NimBLEAdvertising *advertisement = NimBLEDevice::getAdvertising();
  advertisement->addServiceUUID(NimBLEUUID((uint16_t)0xFFF0));
  advertisement->setScanResponse(true);
  Serial.printf("FAKE DOT %s\n", NimBLEDevice::getAddress().toString().c_str());
}

void loop() {
  static uint32_t statusMs = 0;
  readPc();
  if (inSession) {
    runSession();
  } else if (linked) {
    startSession();
  } else if (kept && !advertising && millis() - awaySinceMs >= awayMs) {
    advertising = NimBLEDevice::getAdvertising()->start();
    advertisingSinceMs = millis();
    neverFoundSaid = false;
  } else if (advertising && !neverFoundSaid && millis() - advertisingSinceMs > NEVER_FOUND_MS) {
    neverFoundSaid = true;
    Serial.println("NOT FOUND by the bridge for 180 s");
  }
  if (millis() - statusMs >= STATUS_MS) {
    statusMs = millis();
    Serial.printf("STATUS %s commands %lu heap %lu\n", linked ? "linked" : advertising ? "advertising" : "away", (unsigned long)commands,
                  (unsigned long)ESP.getFreeHeap());
  }
  delay(5);
}
