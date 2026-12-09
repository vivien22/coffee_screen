// Coffee bridge (env esp32s3_bridge): the ESP32-S3 between the coffee machine (its Arduino Nano R4, coffee_screen) and the rest.
// - USB: the board is the USB host of the R4 and talks to its console, like the phone app does.
// - Scale: it connects to the Timemore Dot and sends each weight to the R4 ("w 36.4"), so that an extraction can stop on the weight.
// - Wi-Fi: http://coffee-screen.local shows the journal page of coffee_screen (curves, settings, weight, tare), /status the state of
//   the bridge. Updates over the Wi-Fi too (env esp32s3_bridge_ota): the only USB port is taken by the R4.
// - The phone app (coffee_screen tools/android) talks to the R4 through it when the R4 is not plugged into the phone:
//   /command?c=... (the console commands j, s and p, answered with the text of the R4), /state (JSON), POST /tare.
// - The R4 asks for a tare with the console line TARE (at its start button, or a short push of its encoder): the scale is tared.
// - R4 update over the Wi-Fi: POST /update with the firmware.bin of coffee_screen (user admin, the OTA password). The bridge restarts
//   the R4 into its bootloader and writes it by DFU, as the Arduino tools do; /state tells how far it is.

#include <Arduino.h>
#include <ArduinoOTA.h>
#include <ESPmDNS.h>
#include <TimemoreDot.h>
#include <UsbCdcHost.h>
#include <WebServer.h>
#include <WiFi.h>

#include "page.h"   // the journal page, generated at the build (tools/embed_page.py)

#if __has_include("wifi_secrets.h")
#include "wifi_secrets.h"
#else
#include "wifi_secrets.example.h"   // the CI: builds, joins no network
#endif

static const char *HOST_NAME = "coffee-screen";

// The Nano R4 running its sketch, and its bootloader (DFU)
static const uint16_t R4_VENDOR = 0x2341;
static const uint16_t R4_PRODUCT = 0x0074;
static const uint16_t R4_BOOTLOADER = 0x0374;

// The whole journal with its curves is about 40 KB of text: the buffer goes to the PSRAM, the internal RAM is for Wi-Fi and Bluetooth
static const size_t ANSWER_SIZE = 96 * 1024;
static const uint32_t ANSWER_TIMEOUT_MS = 10000;

static UsbCdcHost r4;
static TimemoreDot dot;
static WebServer web(80);

static SemaphoreHandle_t r4WriteLock;   // the web page and the weight task both write to the R4

static char *answer = nullptr;
static volatile size_t answerLength = 0;
static volatile bool collecting = false;

static volatile uint32_t weightsSent = 0;
static volatile uint32_t weightsFailed = 0;
static volatile bool tareAsked = false;   // the R4 printed TARE (or POST /tare): the scale task tares the scale

// The R4 update: the image received, and where the update is
static const size_t IMAGE_SIZE = 256 * 1024;
static uint8_t *image = nullptr;
static size_t imageLength = 0;
static bool imageTooBig = false;
static bool imageComplete = false;   // the upload of the image ended (UPLOAD_FILE_END): only such an image is written
static volatile bool updating = false;
static char updateText[160] = "none since the start";
static volatile int updatePercent = -1;   // the writing, -1 outside it

// ---------------------------------------------------------------- R4

// Runs in the USB task. The text of the R4 is kept while an answer is awaited; every line is looked at for TARE, an answer or not.
static void onR4Data(const uint8_t *data, size_t length) {
  if (collecting && answerLength + length <= ANSWER_SIZE) {
    memcpy(answer + answerLength, data, length);
    answerLength = answerLength + length;
  }

  static char line[8];
  static size_t lineLength = 0;
  for (size_t i = 0; i < length; i++) {
    const char c = (char)data[i];
    if (c == '\n' || c == '\r') {
      if (lineLength == 4 && memcmp(line, "TARE", 4) == 0) {
        tareAsked = true;
      }
      lineLength = 0;
    } else if (lineLength < sizeof(line)) {
      line[lineLength++] = c;
    }   // a longer line is not TARE: it stays full until its end
  }
}

static bool writeToR4(const char *text) {
  xSemaphoreTake(r4WriteLock, portMAX_DELAY);
  const bool sent = r4.write(reinterpret_cast<const uint8_t *>(text), strlen(text));
  xSemaphoreGive(r4WriteLock);
  return sent;
}

// ---------------------------------------------------------------- Scale

// Runs the connection to the scale (update() blocks while it connects: not in the loop, which serves the web page)
static void scaleTask(void *) {
  for (;;) {
    const bool wasConnected = dot.isConnected();
    dot.update();
    // The tare is sent from this task only (never while update() connects, configures or deletes the client), and only when the
    // scale was connected before and after this update(): a tare asked while it was away or connecting is dropped (never a tare on
    // connection)
    if (tareAsked) {
      tareAsked = false;
      if (wasConnected && dot.isConnected()) {
        dot.tare();   // the tared weights follow; the R4 waits for them before its pump starts
      }
    }
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

// Sends each new weight to the R4 at once. The R4 takes the scale as gone after 600 ms without a weight (SCALE_TIMEOUT_MS of
// coffee_screen), so this task never waits for the web page.
static void weightTask(void *) {
  for (;;) {
    TimemoreDot::Reading reading;
    if (dot.takeReading(reading) && r4.isConnected()) {
      char line[24];
      snprintf(line, sizeof(line), "w %.1f\n", reading.grams);   // the format of the phone app (MachineLink.sendWeight)
      if (writeToR4(line)) {
        weightsSent = weightsSent + 1;
      } else {
        weightsFailed = weightsFailed + 1;
      }
    }
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

// ---------------------------------------------------------------- R4 update (DFU)

static void setUpdate(const char *text) {
  strncpy(updateText, text, sizeof(updateText) - 1);
  updateText[sizeof(updateText) - 1] = '\0';
}

// The DFU requests go to the interface of the bootloader
class R4Dfu : public DfuTransport {
  public:
    bool out(uint8_t request, uint16_t value, const uint8_t *data, uint16_t length) override {
      return r4.control(0x21, request, value, r4.dfuInterface().interface, const_cast<uint8_t *>(data), length, 5000);
    }
    bool in(uint8_t request, uint16_t value, uint8_t *data, uint16_t length) override {
      return r4.control(0xA1, request, value, r4.dfuInterface().interface, data, length, 5000);
    }
    void sleepMs(uint32_t ms) override {
      vTaskDelay(pdMS_TO_TICKS(ms ? ms : 1));
    }
    bool present() override {
      return r4.isInBootloader();   // false once the bootloader left the bus (it resets after the image is kept)
    }
};

static void onUpdateProgress(size_t done, size_t total, void *) {
  updatePercent = (int)(done * 100 / total);
}

static bool waitFor(bool (*condition)(), uint32_t ms) {
  const uint32_t start = millis();
  while (!condition()) {
    if (millis() - start > ms) {
      return false;
    }
    delay(50);
  }
  return true;
}

static void updateTask(void *) {
  if (!r4.isInBootloader()) {
    setUpdate("restarting the R4 into its bootloader");
    if (!r4.rebootToBootloader()) {
      setUpdate("failed: the R4 is not connected");
    } else if (!waitFor([] { return r4.isInBootloader(); }, 10000)) {
      setUpdate("failed: the bootloader of the R4 did not come (its old firmware runs on)");
    }
  }
  if (r4.isInBootloader()) {
    setUpdate("writing");
    updatePercent = 0;
    R4Dfu dfu;
    const char *error = dfuDownload(dfu, r4.dfuInterface(), image, imageLength, onUpdateProgress, nullptr);
    updatePercent = -1;
    if (error) {
      char text[160];
      snprintf(text, sizeof(text), "failed: %s (the R4 waits in its bootloader: send the update again)", error);
      setUpdate(text);
    } else {
      setUpdate("written, the R4 restarts");
      dfuDetach(dfu, r4.dfuInterface());
      setUpdate(waitFor([] { return r4.isConnected(); }, 15000) ? "done: the R4 runs its new firmware"
                                                                 : "written, but the R4 did not come back: press its reset button");
    }
  }
  updating = false;
  vTaskDelete(nullptr);
}

// ---------------------------------------------------------------- Web

// The journal and the lists of settings are complete when their last line is END
static bool endsWithEnd() {
  const size_t length = answerLength;
  return (length >= 5 && memcmp(answer + length - 5, "END\r\n", 5) == 0) || (length >= 4 && memcmp(answer + length - 4, "END\n", 4) == 0);
}

// The change of one setting is complete on its line "OK ..." or "ERR ...", ended
static bool hasReply() {
  const size_t length = answerLength;
  size_t lineStart = 0;
  for (size_t i = 0; i < length; i++) {
    if (answer[i] != '\n') {
      continue;
    }
    const char *line = answer + lineStart;
    const size_t lineLength = i - lineStart;
    if ((lineLength >= 3 && memcmp(line, "OK ", 3) == 0) || (lineLength >= 4 && memcmp(line, "ERR ", 4) == 0)) {
      return true;
    }
    lineStart = i + 1;
  }
  return false;
}

// The performance line (command p) is complete on its line "PERF ...", ended
static bool hasPerfLine() {
  const size_t length = answerLength;
  size_t lineStart = 0;
  for (size_t i = 0; i < length; i++) {
    if (answer[i] != '\n') {
      continue;
    }
    if (i - lineStart >= 5 && memcmp(answer + lineStart, "PERF ", 5) == 0) {
      return true;
    }
    lineStart = i + 1;
  }
  return false;
}

static bool isDigits(const char *text, size_t length) {
  if (length == 0) {
    return false;
  }
  for (size_t i = 0; i < length; i++) {
    if (!isdigit((unsigned char)text[i])) {
      return false;
    }
  }
  return true;
}

// The commands the web may send, those of the phone app (MainActivity.Bridge): j, s, "s @N", "s [@N ]name value", and p (the
// performance line of the R4, to read its loop time over the Wi-Fi: it also starts the maxima again, as on the serial line).
// Returns 0 if refused, 1 for those answered by a list ending with END, 2 for a change answered by OK or ERR, 3 for p (a PERF line).
static int commandKind(const char *command) {
  if (strcmp(command, "p") == 0) {
    return 3;
  }
  if (strcmp(command, "j") == 0 || strcmp(command, "s") == 0) {
    return 1;
  }
  if (strncmp(command, "s ", 2) != 0) {
    return 0;
  }
  const char *rest = command + 2;
  if (rest[0] == '@' && rest[1] >= '0' && rest[1] <= '7') {
    if (rest[2] == '\0') {
      return 1;   // the list of a profile
    }
    if (rest[2] != ' ') {
      return 0;
    }
    rest += 3;
  }
  // name: 1 to 16 lower case letters
  size_t nameLength = 0;
  while (rest[nameLength] >= 'a' && rest[nameLength] <= 'z') {
    nameLength++;
  }
  if (nameLength == 0 || nameLength > 16 || rest[nameLength] != ' ') {
    return 0;
  }
  // value: 1 to 6 digits, maybe one decimal after a point or a comma
  const char *value = rest + nameLength + 1;
  const char *point = strpbrk(value, ".,");
  if (point == nullptr) {
    return strlen(value) <= 6 && isDigits(value, strlen(value)) ? 2 : 0;
  }
  return point - value <= 6 && isDigits(value, point - value) && strlen(point + 1) == 1 && isDigits(point + 1, 1) ? 2 : 0;
}

// Sends one command to the R4 and answers the web with its text: 200, 206 if cut (sent all the same), 503 without the R4, 504 without
// an answer. The web is served by the loop only: one command at a time.
static void exchange(const char *command, int kind) {
  if (!r4.isConnected()) {
    web.send(503, "text/plain", "The Nano R4 is not connected.\n");
    return;
  }

  char line[48];
  snprintf(line, sizeof(line), "%s\n", command);
  answerLength = 0;
  collecting = true;
  const bool sent = writeToR4(line);
  const uint32_t start = millis();
  bool complete = false;
  while (sent && r4.isConnected() && millis() - start < ANSWER_TIMEOUT_MS) {
    complete = kind == 3 ? hasPerfLine() : kind == 2 ? hasReply() : endsWithEnd();
    if (complete) {
      break;
    }
    delay(20);
  }
  collecting = false;

  if (answerLength == 0) {
    web.send(504, "text/plain", sent ? "No answer from the Nano R4.\n" : "Could not send to the Nano R4.\n");
    return;
  }
  answer[answerLength] = '\0';
  web.send_P(complete ? 200 : 206, "text/plain", answer);   // a cut answer is still shown, and says so
}

// The journal page of coffee_screen, with its link to the machine through this bridge (web/bridge_shim.js)
static void handlePage() {
  web.sendHeader("Content-Encoding", "gzip");
  web.sendHeader("Cache-Control", "no-cache");
  web.send_P(200, "text/html; charset=utf-8", reinterpret_cast<PGM_P>(PAGE_GZ), sizeof(PAGE_GZ));
}

static void handleStatus() {
  const TimemoreDot::Reading reading = dot.reading();
  char scale[160];
  if (dot.isConnected()) {
    snprintf(scale, sizeof(scale), "connected, <b>%.1f g</b>, battery %d %%", reading.grams, dot.batteryPercent());
  } else {
    snprintf(scale, sizeof(scale), "%s (switch it on, and close the scale in the phone app)", TimemoreDot::stateName(dot.state()));
  }

  String page = F("<!DOCTYPE html><meta name=viewport content='width=device-width'><title>Coffee bridge</title>"
                  "<h2>Coffee bridge</h2><p><a href=/>The journal and its curves</a></p><p>Nano R4: <b>");
  page += r4.isConnected() ? F("connected") : r4.isInBootloader() ? F("in its bootloader") : F("absent");
  page += F("</b><br>Scale: ");
  page += scale;
  page += F("<br>Weights sent to the R4: ");
  page += (unsigned long)weightsSent;
  if (weightsFailed) {
    page += F(" (failed: ");
    page += (unsigned long)weightsFailed;
    page += F(")");
  }
  page += F("</p><form method=post action=/tare><button>Tare</button></form>"
            "<p><a href=/journal>The journal as text</a></p><p>R4 update: ");
  page += updateText;
  if (updatePercent >= 0) {
    page += ' ';
    page += updatePercent;
    page += '%';
  }
  page += F("</p><form method=post action=/update enctype=multipart/form-data><input type=file name=firmware accept=.bin> "
            "<button>Update the R4</button></form><p>Wi-Fi ");
  page += WiFi.RSSI();
  page += F(" dBm<br>Built " __DATE__ " " __TIME__ "<br>Free memory ");
  page += ESP.getFreeHeap();
  page += F(" B</p>");
  web.send(200, "text/html", page);
}

static const char *UPDATE_USER = "admin";

// The body of POST /update, piece by piece (a multipart form: the file field)
static void handleUpdateUpload() {
  HTTPUpload &upload = web.upload();
  if (updating || image == nullptr || !web.authenticate(UPDATE_USER, OTA_PASSWORD)) {
    return;
  }
  if (upload.status == UPLOAD_FILE_START) {
    imageLength = 0;
    imageTooBig = false;
    imageComplete = false;
  } else if (upload.status == UPLOAD_FILE_END) {
    imageComplete = true;
  } else if (upload.status == UPLOAD_FILE_ABORTED) {
    imageLength = 0;
    imageComplete = false;
  } else if (upload.status == UPLOAD_FILE_WRITE) {
    if (imageLength + upload.currentSize > IMAGE_SIZE) {
      imageTooBig = true;
    } else {
      memcpy(image + imageLength, upload.buf, upload.currentSize);
      imageLength += upload.currentSize;
    }
  }
}

static void handleUpdate() {
  if (!web.authenticate(UPDATE_USER, OTA_PASSWORD)) {
    web.requestAuthentication();
    return;
  }
  if (updating) {
    web.send(409, "text/plain", "An update is already going on.\n");
    return;
  }
  if (image == nullptr) {
    web.send(503, "text/plain", "No PSRAM on this board: no room for the firmware.\n");
    return;
  }
  // Only an image whose upload ended in this request: never what an earlier, cut or refused upload left
  const char *wrong = !imageComplete ? "no complete firmware file in the request"
                      : imageTooBig  ? "too big for the Nano R4"
                                     : checkR4Image(image, imageLength);
  imageComplete = false;
  if (wrong) {
    char text[128];
    snprintf(text, sizeof(text), "Refused, nothing was written: %s.\n", wrong);
    web.send(400, "text/plain", text);
    return;
  }
  if (!r4.isConnected() && !r4.isInBootloader()) {
    web.send(503, "text/plain", "The Nano R4 is not connected.\n");
    return;
  }
  updating = true;
  setUpdate("starting");
  xTaskCreate(updateTask, "r4update", 6144, nullptr, 2, nullptr);
  char text[128];
  snprintf(text, sizeof(text), "Update of the Nano R4 started (%u bytes): follow it on / or /state.\n", (unsigned)imageLength);
  web.send(202, "text/plain", text);
}

// 303: the tare is ASKED (the scale task sends it); 503: the scale is not connected
static void handleTare() {
  const bool done = dot.isConnected();
  if (done) {
    tareAsked = true;   // sent by the scale task
  }
  web.sendHeader("Location", "/status");
  web.send(done ? 303 : 503, "text/plain", done ? "" : "The scale is not connected.\n");
}

static void handleJournal() {
  exchange("j", 1);
}

// /command?c=s%20@2 : a console command of the phone app, answered with the text of the R4
static void handleCommand() {
  const String command = web.arg("c");
  const int kind = command.length() < 40 ? commandKind(command.c_str()) : 0;
  if (kind == 0) {
    web.send(400, "text/plain", "Not a command of the app: j, s, s @N, s [@N ]name value, p.\n");
    return;
  }
  exchange(command.c_str(), kind);
}

// /state : what the phone app shows, polled by it. grams is null without a weight.
static void handleState() {
  const TimemoreDot::Reading reading = dot.reading();
  const bool connected = dot.isConnected();
  char grams[16];
  if (connected && reading.sequence != 0) {
    snprintf(grams, sizeof(grams), "%.1f", reading.grams);
  } else {
    strcpy(grams, "null");
  }
  char json[480];
  snprintf(json, sizeof(json),
           "{\"r4\":%s,\"bootloader\":%s,\"scale\":\"%s\",\"grams\":%s,\"battery\":%d,\"weightsSent\":%lu,\"weightsFailed\":%lu,"
           "\"rssi\":%d,\"usb\":\"%s\",\"updating\":%s,\"update\":\"%s\",\"updatePercent\":%d}",
           r4.isConnected() ? "true" : "false", r4.isInBootloader() ? "true" : "false", TimemoreDot::stateName(dot.state()), grams,
           connected ? dot.batteryPercent() : -1, (unsigned long)weightsSent, (unsigned long)weightsFailed, (int)WiFi.RSSI(),
           r4.status(), updating ? "true" : "false", updateText, (int)updatePercent);
  web.sendHeader("Cache-Control", "no-store");
  web.send(200, "application/json", json);
}

// ---------------------------------------------------------------- Diagnostic (env esp32s3_bridge_diag)
// The USB port stays a serial line to the PC (no R4): it tells what the Wi-Fi and the scale do.
#if ARDUINO_USB_CDC_ON_BOOT
static void printState() {
  static uint32_t lastMs = 0;
  static uint32_t lastScanMs = 0;
  if (millis() - lastMs < 5000) {
    return;
  }
  lastMs = millis();

  const TimemoreDot::Reading reading = dot.reading();
  Serial.printf("Scale: %s, %.1f g\n", TimemoreDot::stateName(dot.state()), reading.grams);

  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("Connected to %s: http://%s (%d dBm)\n", WIFI_SSID, WiFi.localIP().toString().c_str(), (int)WiFi.RSSI());
    return;
  }
  if (lastScanMs != 0 && millis() - lastScanMs < 30000) {   // a scan stops the connection being tried: give it time
    Serial.printf("Connecting to %s (status %d)\n", WIFI_SSID, (int)WiFi.status());
    return;
  }
  lastScanMs = millis();
  Serial.printf("Not connected to %s (status %d). Networks seen:\n", WIFI_SSID, (int)WiFi.status());
  WiFi.disconnect();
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

// ----------------------------------------------------------------

void setup() {
  r4WriteLock = xSemaphoreCreateMutex();
  answer = static_cast<char *>(psramFound() ? ps_malloc(ANSWER_SIZE + 1) : malloc(ANSWER_SIZE + 1));
  image = static_cast<uint8_t *>(psramFound() ? ps_malloc(IMAGE_SIZE) : nullptr);   // no PSRAM: no update (too big for the RAM)

#if ARDUINO_USB_CDC_ON_BOOT
  Serial.begin(115200);
  WiFi.onEvent([](arduino_event_id_t, arduino_event_info_t info) {
    Serial.printf("Wi-Fi disconnected, reason %d\n", (int)info.wifi_sta_disconnected.reason);
  }, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  dot.setLog(&Serial);
#else
  r4.setDfuProduct(R4_BOOTLOADER);
  r4.begin(R4_VENDOR, R4_PRODUCT, onR4Data);
#endif

  WiFi.setHostname(HOST_NAME);
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);   // it connects again by itself after a loss

  dot.begin();   // never a tare on connection: the R4 takes the weight at the start of the extraction as its zero
  xTaskCreate(scaleTask, "scale", 8192, nullptr, 3, nullptr);
  xTaskCreate(weightTask, "weights", 4096, nullptr, 4, nullptr);

  ArduinoOTA.setHostname(HOST_NAME);      // also starts the .local name
  ArduinoOTA.setPassword(OTA_PASSWORD);
  ArduinoOTA.begin();
  MDNS.addService("http", "tcp", 80);

  web.on("/", handlePage);
  web.on("/status", handleStatus);
  web.on("/journal", handleJournal);
  web.on("/command", handleCommand);
  web.on("/state", handleState);
  web.on("/tare", HTTP_POST, handleTare);
  web.on("/update", HTTP_POST, handleUpdate, handleUpdateUpload);
  web.begin();
}

void loop() {
#if ARDUINO_USB_CDC_ON_BOOT
  printState();
#endif
  if (!updating) {
    ArduinoOTA.handle();   // never an update of the bridge (and its restart) while it writes the R4
  }
  web.handleClient();
  delay(2);
}
