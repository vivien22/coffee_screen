// Coffee bridge (env esp32s3_bridge), first test: the ESP32-S3 is the USB host of the Nano R4 of the coffee machine (coffee_screen).
// It sends "j" to the console of the R4 and shows the answer in a web page: http://coffee-screen.local
// The only USB port is taken by the R4: everything is seen over the Wi-Fi, and updated too (env esp32s3_bridge_ota).

#include <Arduino.h>
#include <ArduinoOTA.h>
#include <ESPmDNS.h>
#include <UsbCdcHost.h>
#include <WebServer.h>
#include <WiFi.h>

#if __has_include("wifi_secrets.h")
#include "wifi_secrets.h"
#else
#include "wifi_secrets.example.h"   // the CI: builds, joins no network
#endif

static const char *HOST_NAME = "coffee-screen";

// The Nano R4 running its sketch (its bootloader is 0x0374, not handled yet)
static const uint16_t R4_VENDOR = 0x2341;
static const uint16_t R4_PRODUCT = 0x0074;

// The whole journal with its curves is about 40 KB of text
static const size_t ANSWER_SIZE = 96 * 1024;
static const uint32_t ANSWER_TIMEOUT_MS = 10000;

static UsbCdcHost r4;
static WebServer web(80);

static char answer[ANSWER_SIZE + 1];
static volatile size_t answerLength = 0;
static volatile bool collecting = false;

// Runs in the USB task
static void onR4Data(const uint8_t *data, size_t length) {
  if (collecting && answerLength + length <= ANSWER_SIZE) {
    memcpy(answer + answerLength, data, length);
    answerLength = answerLength + length;
  }
}

// The journal is complete when its last line is END
static bool answerComplete() {
  const size_t length = answerLength;
  return (length >= 5 && memcmp(answer + length - 5, "END\r\n", 5) == 0) || (length >= 4 && memcmp(answer + length - 4, "END\n", 4) == 0);
}

static void handleRoot() {
  String page = F("<!DOCTYPE html><meta name=viewport content='width=device-width'><title>Coffee bridge</title>"
                  "<h2>Coffee bridge</h2><p>Nano R4: <b>");
  page += r4.isConnected() ? F("connected") : F("absent");
  page += F("</b></p><p><a href=/journal>Read the journal</a></p><p>Built " __DATE__ " " __TIME__ "<br>Free memory ");
  page += ESP.getFreeHeap();
  page += F(" B</p>");
  web.send(200, "text/html", page);
}

static void handleJournal() {
  if (!r4.isConnected()) {
    web.send(503, "text/plain", "The Nano R4 is not connected.\n");
    return;
  }

  answerLength = 0;
  collecting = true;
  const uint8_t command = 'j';
  const bool sent = r4.write(&command, 1);
  const uint32_t start = millis();
  while (sent && r4.isConnected() && !answerComplete() && millis() - start < ANSWER_TIMEOUT_MS) {
    delay(20);
  }
  collecting = false;

  if (answerLength == 0) {
    web.send(504, "text/plain", sent ? "No answer from the Nano R4.\n" : "Could not send to the Nano R4.\n");
    return;
  }
  answer[answerLength] = '\0';
  web.send_P(answerComplete() ? 200 : 206, "text/plain", answer);   // a cut answer is still shown, and says so
}

// Env esp32s3_bridge_diag: the USB port stays a serial line to the PC (no R4) and tells what the Wi-Fi does
#if ARDUINO_USB_CDC_ON_BOOT
static void printWifiState() {
  static uint32_t lastMs = 0;
  if (millis() - lastMs < 5000) {
    return;
  }
  lastMs = millis();

  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("Connected to %s: http://%s (%d dBm)\n", WIFI_SSID, WiFi.localIP().toString().c_str(), (int)WiFi.RSSI());
    return;
  }
  Serial.printf("Not connected to %s (status %d). Networks seen:\n", WIFI_SSID, (int)WiFi.status());
  WiFi.disconnect();                       // a scan fails while a connection is being tried
  delay(500);
  const int count = WiFi.scanNetworks();   // blocks a few seconds
  Serial.printf("  %d network(s)\n", count);   // negative: the scan itself failed
  for (int i = 0; i < count; i++) {
    Serial.printf("  %-32s channel %2d  %4d dBm  security %d\n", WiFi.SSID(i).c_str(), (int)WiFi.channel(i), (int)WiFi.RSSI(i), (int)WiFi.encryptionType(i));
  }
  WiFi.scanDelete();
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
}
#endif

void setup() {
#if ARDUINO_USB_CDC_ON_BOOT
  Serial.begin(115200);
  WiFi.onEvent([](arduino_event_id_t, arduino_event_info_t info) {
    Serial.printf("Wi-Fi disconnected, reason %d\n", (int)info.wifi_sta_disconnected.reason);
  }, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
#else
  r4.begin(R4_VENDOR, R4_PRODUCT, onR4Data);
#endif

  WiFi.setHostname(HOST_NAME);
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);   // it connects again by itself after a loss

  ArduinoOTA.setHostname(HOST_NAME);      // also starts the .local name
  ArduinoOTA.setPassword(OTA_PASSWORD);
  ArduinoOTA.begin();
  MDNS.addService("http", "tcp", 80);

  web.on("/", handleRoot);
  web.on("/journal", handleJournal);
  web.begin();
}

void loop() {
#if ARDUINO_USB_CDC_ON_BOOT
  printWifiState();
#endif
  ArduinoOTA.handle();
  web.handleClient();
  delay(2);
}
