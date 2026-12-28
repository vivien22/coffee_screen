// Coffee bridge (env esp32s3_bridge): the ESP32-S3 between the coffee machine (its Arduino Nano R4, coffee_screen) and the rest.
// - USB: the board is the USB host of the R4 and talks to its console, like the phone app does.
// - Scale: it connects to the Timemore Dot and sends each weight to the R4 ("w 36.4"), so that an extraction can stop on the weight.
// - Wi-Fi: http://coffee-screen.local shows the journal page of coffee_screen (curves, settings, weight, tare), /status the state of
//   the bridge. Updates over the Wi-Fi too (env esp32s3_bridge_ota): the only USB port is taken by the R4.
// - The phone app (app/ in this repository) talks to the R4 through it when the R4 is not plugged into the phone:
//   POST /command?c=... (the console commands j, s and p, answered with the text of the R4), /state (JSON), POST /tare.
//   What makes something act wants a POST with the header X-Coffee: 1 (ActionRequest.h). Every route wants to be asked by a name of the
//   bridge or by its address (HostName.h).
// - The last complete journal read from the R4 is kept (PSRAM and flash): when the R4 is off or silent, j is answered with that copy,
//   marked by the header X-Journal-Time. The bridge reads it by itself when the R4 connects and on its line NEWSHOT (a line of the
//   journal was written), so that the copy has the last curves.
// - The R4 asks for a tare with the console line TARE (at its start button, or a short push of its encoder): the scale is tared.
// - Fast curves: during an extraction the R4 prints a sample every 100 ms ("S ..." lines). They are taken out of its text (never in
//   /console nor in an answer) and gathered (PSRAM); a coffee it keeps becomes one file in the flash, the last 10 at most: GET /fast.
// - R4 update over the Wi-Fi: POST /update with the firmware.bin of coffee_screen (user admin, the OTA password). The bridge restarts
//   the R4 into its bootloader and writes it by DFU, as the Arduino tools do; /state tells how far it is. An image sent while the
//   R4 is absent (the machine is off) is kept PENDING (in the PSRAM, and a copy in the flash: a restart of the bridge keeps it) and
//   written when the R4 comes back; it stays pending until the R4 runs it: a write cut by the machine switched off leaves the R4 in
//   its bootloader, and is tried again at its next start (3 tries at most). POST /update/cancel drops it.
// - Versions: the bridge's own (git, tools/version.py), the R4's (its answer to v, asked at each connection) and the pending image's
//   (the text COFFEE_VERSION= in it), on /status and /state.
// - The phone app over the Wi-Fi: POST /app with its APK (user admin, the OTA password) keeps it in the flash, GET /app.apk gives it
//   back, /state tells its MD5 (appMd5): the app offers to install it when it is not the one it runs.

#include <Arduino.h>
#include <ArduinoOTA.h>
#include <ESPmDNS.h>
#include <LittleFS.h>
#include <MD5Builder.h>
#include <Preferences.h>
#include <TimemoreDot.h>
#include <UsbCdcHost.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_flash.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <time.h>

#include <EventLog.h>

#include "ActionRequest.h"
#include "BootHistory.h"
#include "CommandKind.h"
#include "FastCurve.h"
#include "FastFiles.h"
#include "HostName.h"
#include "JournalReads.h"
#include "ListAnswer.h"
#include "LoopWatch.h"
#include "RoamRepeats.h"
#include "SampleSplit.h"
#include "page.h"      // the journal page, generated at the build (tools/embed_page.py)
#include "version.h"   // BRIDGE_VERSION, generated at the build (tools/version.py)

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

static SemaphoreHandle_t r4WriteLock;   // the web page and the weight task both write to the R4

// ---------------------------------------------------------------- Event log
// The last events (Wi-Fi lost and back, Bluetooth errors, USB device gone, restarts), at /log. Kept in the RTC memory that survives a
// software reset, a crash or the watchdog (not a power loss): what happened just before a restart is still there after it.
static const size_t EVENT_STORAGE_SIZE = 7216;   // 90 events (the RTC memory of the ESP32-S3 is 8 KB)
// (declared before eventStorage, so that this one stays where the older firmware had it and its events are still there after the update)
RTC_NOINIT_ATTR static RunTrace runTrace;
RTC_NOINIT_ATTR static uint32_t eventStorage[EVENT_STORAGE_SIZE / 4];
static EventLog events;
static SemaphoreHandle_t eventLock;

// The causes of the last 20 starts, at the top of /log (BootHistory.h): in NVS and not in LittleFS, because NVS replaces a value in one
// piece and needs no file system, which may fail to mount and is then formatted
static BootHistory bootHistory;   // written by setup() only, before the web server

static void logEvent(const char *format, ...) __attribute__((format(printf, 1, 2)));
static void logEvent(const char *format, ...) {
  char text[EventLog::TEXT_SIZE + 24];
  va_list args;
  va_start(args, format);
  vsnprintf(text, sizeof(text), format, args);
  va_end(args);
  if (eventLock == nullptr) {
    return;
  }
  xSemaphoreTake(eventLock, portMAX_DELAY);
  events.add(millis(), text);
  xSemaphoreGive(eventLock);
#if ARDUINO_USB_CDC_ON_BOOT
  Serial.printf("[%8.3f s] %s\n", millis() / 1000.0f, text);   // the diagnostic env shows them live
#endif
}

// What the scale library says (state changes, failed connections, Bluetooth errors), line by line, into the log
class ScaleLogPrint : public Print {
  public:
    size_t write(uint8_t c) override {
      if (c == '\n') {
        line_[length_] = '\0';
        if (length_ > 0) {
          logEvent("scale: %s", line_);
        }
        length_ = 0;
      } else if (c != '\r' && length_ < sizeof(line_) - 1) {
        line_[length_++] = (char)c;
      }
      return 1;
    }
  private:
    char line_[EventLog::TEXT_SIZE - 8];
    size_t length_ = 0;
};
static ScaleLogPrint scaleLog;

static const char *resetReasonName(esp_reset_reason_t reason) {
  switch (reason) {
    case ESP_RST_POWERON: return "power on";
    case ESP_RST_SW: return "software restart (update or OTA)";
    case ESP_RST_PANIC: return "CRASH (panic)";
    case ESP_RST_INT_WDT: return "CRASH (interrupt watchdog)";
    case ESP_RST_TASK_WDT: return "CRASH (task watchdog)";
    case ESP_RST_WDT: return "CRASH (watchdog)";
    case ESP_RST_BROWNOUT: return "BROWNOUT (supply dipped)";
    case ESP_RST_DEEPSLEEP: return "deep sleep";
    case ESP_RST_EXT: return "reset pin";
    default: return "unknown";
  }
}

// The reasons of a Wi-Fi loss that matter here (esp_wifi_types.h); the others by their number only
static const char *wifiReasonName(int reason) {
  switch (reason) {
    case 2: return "auth expired";
    case 4: return "inactivity";
    case 8: return "left by the access point";
    case 15: return "4-way handshake timeout (password?)";
    case 200: return "beacon timeout (signal lost)";
    case 201: return "no access point found";
    case 202: return "authentication failed (password?)";
    case 203: return "association failed";
    case 204: return "handshake timeout";
    case 205: return "connection failed";
    default: return "";
  }
}

static char *answer = nullptr;
static volatile size_t answerLength = 0;
static volatile bool collecting = false;
static volatile uint32_t lastDataMs = 0;   // when the R4 last sent something while an answer was awaited (the end of a free command)

// The console of the status page: EVERYTHING the R4 says, kept in a ring (the last CONSOLE_SIZE bytes) with a count of the bytes ever
// received, so that a page can follow a long test (c filter, with its silences) by asking for what came after the
// position it has (asked by the user 2026-12-11: the answer of /command is cut at the first silence).
static const size_t CONSOLE_SIZE = 16 * 1024;
static char *consoleRing = nullptr;
static volatile uint32_t consoleTotal = 0;
static SemaphoreHandle_t consoleLock = nullptr;

static volatile uint32_t weightsSent = 0;
static volatile uint32_t weightsFailed = 0;
static volatile bool tareAsked = false;   // the R4 printed TARE (or POST /tare): the scale task tares the scale

// The copy of the journal to read again by the loop (refreshJournal()): asked by NEWSHOT and by the connection of the R4
static JournalReads journalReads;
// The bridge reads for itself (h every 2 s, the journal for its copy): the answer is not shown in the console of /status. Only the
// answer: what else the R4 says meanwhile (the lines of a test that runs) is shown once the read is over (endAnswer()).
static volatile bool quietRead = false;

// The R4 update. An upload lands in `received`; once checked it becomes `image` (the two are swapped), the pending image: a refused
// upload never spoils the one that waits for the R4.
static const size_t IMAGE_SIZE = 256 * 1024;
static uint8_t *received = nullptr;
static size_t receivedLength = 0;
static bool imageTooBig = false;
static bool imageComplete = false;   // the upload of the image ended (UPLOAD_FILE_END): only such an image is written
static uint8_t *image = nullptr;
static size_t imageLength = 0;
static volatile bool updating = false;
static volatile uint32_t lastUploadMs = 0;      // the last piece of a POST /update or /app received (0: none): the Wi-Fi does not move then
static volatile bool bridgeOtaRunning = false;  // the bridge itself is being updated (ArduinoOTA)
static LoopWatch loopWatch;                     // restarts the bridge when loop() is frozen (loopWatchTask())

// The core sends a whole answer in one call, which lasts as long as the browser goes on taking it: on a weak Wi-Fi the page or the
// journal could look like a frozen loop. Sent piece by piece, each piece taken is a sign of life. A browser that takes nothing for 10 s
// is given up by the core.
// Every route goes through its on(), which hides the one of the core: nothing is answered, nor kept of an upload, when the bridge is asked
// by a name that is not its own (HostName.h).
class PieceWebServer : public WebServer {
  public:
    using WebServer::WebServer;
    typedef void (*Handler)();

    void on(const char *path, Handler handler) { on(path, HTTP_ANY, handler); }
    void on(const char *path, HTTPMethod method, Handler handler) {
      WebServer::on(path, method, [this, handler] {
        if (hostAllowed()) {
          handler();
        }
      });
    }
    void on(const char *path, HTTPMethod method, Handler handler, Handler upload) {
      WebServer::on(path, method, [this, handler] {
        if (hostAllowed()) {
          handler();
        }
      }, [this, upload] {   // each piece of the body: the core reads it all before the answer
        if (hostKnown()) {
          upload();
        } else if (header("Content-Type").startsWith("multipart/")) {
          loopWatch.alive(millis());   // (dropped, but the loop is not frozen: as an upload without the password)
        }
      });
    }

  protected:
    size_t _currentClientWrite(const char *data, size_t length) override {
      static const size_t PIECE = 1024;
      size_t sent = 0;
      while (sent < length) {
        const size_t piece = min(length - sent, PIECE);
        const size_t taken = _currentClient.write(data + sent, piece);
        sent += taken;
        if (taken < piece) {
          break;
        }
        loopWatch.alive(millis());
      }
      return sent;
    }
    size_t _currentClientWrite_P(PGM_P data, size_t length) override {
      return _currentClientWrite(data, length);   // the flash is read like the RAM on the ESP32
    }

  public:
    // The number given with the last 401 is good for ONE request: an answer caught on the network cannot be sent again
    void spendNonce() {
      _snonce = "";
    }

  private:
    bool hostKnown() { return hostIsBridge(header("Host").c_str(), HOST_NAME); }

    // Answers itself when it says no; the name received is not repeated
    bool hostAllowed() {
      if (hostKnown()) {
        return true;
      }
      send(403, "text/plain", String("Not a name of the coffee bridge: use http://") + HOST_NAME + ".local or http://" + WiFi.localIP().toString() + "\n");
      return false;
    }
};
static PieceWebServer web(80);
static char updateText[160] = "none since the start";
static volatile int updatePercent = -1;   // the writing, -1 outside it

// The pending image: kept until it is written, with a copy in the flash (LittleFS) so that a restart of the bridge keeps it
static const int MAX_TRIES = R4_UPDATE_TRIES;   // for one image; then it is dropped (the R4 needs a look)
static const uint32_t SETTLE_MS = 3000;   // after the R4 appears, before it is restarted into its bootloader
static bool pending = false;
static bool startAsked = false;           // try now: set at the upload and when the R4 appears (never in a loop on a failure)
static uint32_t startAtMs = 0;
static int tries = 0;
static uint32_t pendingSinceMs = 0;
static char pendingVersion[VERSION_SIZE] = "";

// The version the R4 runs: its answer to v, asked once it is connected. Kept when it goes (the last one seen).
static char r4Version[VERSION_SIZE] = "unknown";
static bool versionAsked = true;          // nothing to ask before the R4 is there
static uint32_t askVersionAtMs = 0;

// ---------------------------------------------------------------- R4

// The line of the R4 being read by onR4Text()
static char r4Line[8 + VERSION_SIZE];
static size_t r4LineLength = 0;

// Adds text to the ring of /console. The caller holds consoleLock.
static void consoleAdd(const char *text, size_t length) {
  if (consoleRing == nullptr) {
    return;
  }
  for (size_t i = 0; i < length; i++) {
    consoleRing[(consoleTotal + i) % CONSOLE_SIZE] = text[i];
  }
  consoleTotal = consoleTotal + length;
}

// The samples of the extraction going on, and of the one to write (FastCurve.h). 120 s at most, about 40 bytes each.
static const size_t FAST_SIZE = 64 * 1024;
static FastCurve fastCurve;
static volatile uint32_t lastSampleMs = 0;

static void onSample(const char *line, size_t length) {
  lastSampleMs = millis();
  if (!fastCurve.add(line, length)) {
    logEvent("Fast curve: a coffee is lost, the one before was not written yet");
  }
}

// The text of the R4 without its samples. It is kept while an answer is awaited; every line is looked at for TARE, an answer or not.
static void onR4Text(const uint8_t *data, size_t length) {
  // Under the lock that askR4() and endAnswer() take: an answer never grows after its end, and no byte is lost or shown twice
  xSemaphoreTake(consoleLock, portMAX_DELAY);
  const bool kept = collecting && answerLength + length <= ANSWER_SIZE;
  if (kept) {
    memcpy(answer + answerLength, data, length);
    answerLength = answerLength + length;
    lastDataMs = millis();
  }
  if (!(quietRead && kept)) {   // a quiet read: shown by endAnswer(), without the answer itself
    consoleAdd(reinterpret_cast<const char *>(data), length);
  }
  xSemaphoreGive(consoleLock);

  for (size_t i = 0; i < length; i++) {
    const char c = (char)data[i];
    if (c == '\n' || c == '\r') {
      if (r4LineLength == 4 && memcmp(r4Line, "TARE", 4) == 0) {
        tareAsked = true;
      } else if (r4LineLength == 7 && memcmp(r4Line, "NEWSHOT", 7) == 0) {
        journalReads.newShot();
      } else if (r4LineLength < sizeof(r4Line)) {
        char version[VERSION_SIZE];
        if (parseVersionLine(r4Line, r4LineLength, version, sizeof(version))) {
          strcpy(r4Version, version);
        }
      }
      r4LineLength = 0;
    } else if (r4LineLength < sizeof(r4Line)) {
      r4Line[r4LineLength++] = c;
    }   // a longer line is neither TARE nor VERSION: it stays full until its end
  }
}

// Runs in the USB task: no flash access here.
static void onR4Data(const uint8_t *data, size_t length) {
  static SampleSplit samples;
  static char text[512 + 1];

  // The machine may be switched off in the middle of a line: its start must not be glued to the first line of the next connection
  static uint32_t lineConnection = 0;
  if (lineConnection != r4.connections()) {
    lineConnection = r4.connections();
    r4LineLength = 0;
    samples.reset();
    fastCurve.clear();   // nor the samples of a coffee cut in the middle to those of the next one, whose "S 0" may be missing
  }

  while (length > 0) {
    const size_t piece = min(length, sizeof(text) - 1);
    const size_t passed = samples.split(reinterpret_cast<const char *>(data), piece, text, onSample);
    if (passed > 0) {   // a sample is no sign that an answer goes on (lastDataMs)
      onR4Text(reinterpret_cast<const uint8_t *>(text), passed);
    }
    data += piece;
    length -= piece;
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
// When the scale and the R4 are both there, the battery goes first ("a 80", the R4 shows it for a second in place of the weight):
// the weights wait for it, BATTERY_WAIT_MS at most (the Dot reports it just after the connection).
static const uint32_t BATTERY_WAIT_MS = 1500;

static void weightTask(void *) {
  bool batteryDone = false;   // sent (or given up) for this connection
  bool waiting = false;
  uint32_t waitingSinceMs = 0;
  for (;;) {
    if (!dot.isConnected() || !r4.isConnected()) {
      batteryDone = false;
      waiting = false;
    } else if (!batteryDone) {
      if (!waiting) {
        waiting = true;
        waitingSinceMs = millis();
      }
      const int percent = dot.batteryPercent();
      if (percent >= 0) {
        char line[12];
        snprintf(line, sizeof(line), "a %d\n", percent);
        batteryDone = writeToR4(line);
      }
      if (millis() - waitingSinceMs >= BATTERY_WAIT_MS) {
        batteryDone = true;
      }
    }
    TimemoreDot::Reading reading;
    if (dot.takeReading(reading) && batteryDone && r4.isConnected()) {
      char line[24];
      snprintf(line, sizeof(line), "w %.1f\n", reading.grams);   // the format of the phone app (MachineLink.sendWeight)
      if (writeToR4(line)) {
        weightsSent = weightsSent + 1;
      } else {
        weightsFailed = weightsFailed + 1;
        static uint32_t lastFailLogMs = 0;
        if (millis() - lastFailLogMs > 30000) {   // not one line for each weight
          lastFailLogMs = millis();
          logEvent("USB: a weight could not be sent to the R4 (%lu failed so far)", (unsigned long)weightsFailed);
        }
      }
    }
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

// ---------------------------------------------------------------- R4 update (DFU)

static void setUpdate(const char *text) {
  logEvent("R4 update: %s", text);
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
      return r4.isInBootloader();
    }
};

static void onUpdateProgress(size_t done, size_t total, void *) {
  updatePercent = (int)(done * 100 / total);
}

// ---------------------------------------------------------------- Fast curves in the flash
// One text file per coffee, the samples as the R4 printed them (FastFiles.h). They give way to the APK and to the pending R4 image.

static const char *FAST_TEMP_FILE = "/fast.tmp";
static const int FAST_LISTED = FAST_FILES_MAX + 2;
static bool flashReady = false;
static uint32_t clockSeconds();

static int listFastFiles(FastFile *files) {
  int count = 0;
  File root = flashReady ? LittleFS.open("/") : File();
  while (root && count < FAST_LISTED) {
    File file = root.openNextFile();
    if (!file) {
      break;
    }
    if (parseFastName(file.name(), files[count])) {
      files[count].size = file.size();
      count++;
    }
    file.close();
  }
  return count;
}

static size_t flashFree() { return LittleFS.totalBytes() - LittleFS.usedBytes(); }

static void removeFastFile(FastFile *files, int &count, int index) {
  char name[64];
  fastFileName(name, sizeof(name), files[index]);
  LittleFS.remove(name);
  files[index] = files[--count];
}

// Removes the oldest curves until `needed` bytes are free (or none is left)
static void makeRoom(size_t needed) {
  if (!flashReady) {
    return;
  }
  FastFile files[FAST_LISTED];
  int count = listFastFiles(files);
  while (count > 0 && flashFree() < needed) {
    int oldest = 0;
    for (int i = 1; i < count; i++) {
      if (files[i].order < files[oldest].order) {
        oldest = i;
      }
    }
    removeFastFile(files, count, oldest);
  }
}

static void writeFastCurve() {
  FastFile files[FAST_LISTED];
  int count = listFastFiles(files);
  FastFile added = {1, fastCurve.number(), clockSeconds(), fastCurve.textLength()};
  for (int i = 0; i < count; i++) {
    added.order = max(added.order, files[i].order + 1);
  }
  int remove;
  while ((remove = fastToRemove(files, count, added.number, added.size, flashFree())) >= 0) {
    removeFastFile(files, count, remove);
  }
  if (flashFree() < added.size + FAST_FREE_KEPT) {
    logEvent("Flash: full, the fast curve of #%d is not kept", added.number);
    return;
  }
  // written aside, then renamed: a restart during the write leaves no half curve
  File file = LittleFS.open(FAST_TEMP_FILE, "w");
  bool saved = file && file.write(reinterpret_cast<const uint8_t *>(fastCurve.text()), added.size) == added.size;
  if (file) {
    file.close();
  }
  // The last bytes go to the flash at the close, which tells no error: the size of the file does
  if (saved) {
    file = LittleFS.open(FAST_TEMP_FILE, "r");
    saved = file && file.size() == added.size;
    file.close();
  }
  char name[64];
  fastFileName(name, sizeof(name), added);
  if (!saved || !LittleFS.rename(FAST_TEMP_FILE, name)) {
    LittleFS.remove(FAST_TEMP_FILE);
    logEvent("Flash: the fast curve of #%d could not be saved", added.number);
  }
}

// Called from the loop: never while samples come in (a flash write holds both cores)
static void saveFastCurve() {
  if (!fastCurve.ready() || millis() - lastSampleMs < 500) {
    return;
  }
  if (flashReady) {
    writeFastCurve();
  }
  fastCurve.done();
}

// ---------------------------------------------------------------- Pending image in the flash

// The image, then a small text: its tries on the first line, its version on the second. The text is written last and removed first:
// an image without it (a write cut by a restart) is never loaded.
static const char *PENDING_IMAGE_FILE = "/pending.bin";
static const char *PENDING_INFO_FILE = "/pending.txt";

static void savePendingInfo() {
  if (!flashReady) {
    return;
  }
  File file = LittleFS.open(PENDING_INFO_FILE, "w");
  if (!file) {
    logEvent("Flash: the pending update could not be saved");
    return;
  }
  file.printf("%d\n%s\n", tries, pendingVersion);
  file.close();
}

static void forgetPendingImage() {
  if (flashReady) {
    LittleFS.remove(PENDING_INFO_FILE);
    LittleFS.remove(PENDING_IMAGE_FILE);
  }
}

static void savePendingImage() {
  if (!flashReady) {
    return;
  }
  forgetPendingImage();
  makeRoom(imageLength + 16 * 1024);
  File file = LittleFS.open(PENDING_IMAGE_FILE, "w");
  bool saved = file && file.write(image, imageLength) == imageLength;
  if (file) {
    file.close();
  }
  // The last bytes go to the flash at the close, which tells no error: the size of the file does
  if (saved) {
    file = LittleFS.open(PENDING_IMAGE_FILE, "r");
    saved = file && file.size() == imageLength;
    file.close();
  }
  if (!saved) {
    LittleFS.remove(PENDING_IMAGE_FILE);
    logEvent("Flash: the pending update could not be saved (kept in the PSRAM only)");
    return;
  }
  savePendingInfo();
}

// At the start: a pending image left by the last run is pending again
static void loadPendingImage() {
  if (!flashReady || image == nullptr || !LittleFS.exists(PENDING_INFO_FILE) || !LittleFS.exists(PENDING_IMAGE_FILE)) {
    return;
  }
  File info = LittleFS.open(PENDING_INFO_FILE, "r");
  const int triesSaved = info ? (int)info.readStringUntil('\n').toInt() : MAX_TRIES;
  String version = info ? info.readStringUntil('\n') : String();
  if (info) {
    info.close();
  }
  File file = LittleFS.open(PENDING_IMAGE_FILE, "r");
  const size_t length = file ? file.size() : 0;
  const bool read = file && length > 0 && length <= IMAGE_SIZE && file.read(image, length) == length;
  if (file) {
    file.close();
  }
  if (!read || checkR4Image(image, length) != nullptr || triesSaved < 0 || triesSaved >= MAX_TRIES || version.length() == 0 ||
      version.length() >= VERSION_SIZE) {
    logEvent("Flash: the saved pending update is dropped (not usable, or its tries are used)");
    forgetPendingImage();
    return;
  }
  imageLength = length;
  tries = triesSaved;
  strcpy(pendingVersion, version.c_str());
  pending = true;
  pendingSinceMs = millis();
  char text[120];
  snprintf(text, sizeof(text), "pending: %s (kept in the flash, %d tries used) waits for the R4", pendingVersion, tries);
  setUpdate(text);
}

// The R4 and the page, for updateR4() (DfuProtocol.h), which holds the sequence
class R4Machine : public R4Link {
  public:
    bool running() override {
      return r4.isConnected();
    }
    bool rebootToBootloader() override {
      return r4.rebootToBootloader();
    }
    void askVersion() override {
      strcpy(r4Version, "unknown");   // the answer of the old firmware does not count
      writeToR4("v\n");
    }
    const char *version() override {
      return r4Version;
    }
    void saveTries() override {
      savePendingInfo();
    }
    void say(const char *text) override {
      updatePercent = -1;
      setUpdate(text);
    }
};

// Tries the pending image. It stays pending until the R4 runs it; after MAX_TRIES tries it is dropped.
static void updateTask(void *) {
  R4Machine machine;
  R4Dfu dfu;
  const bool done = updateR4(machine, dfu, r4.dfuInterface(), {image, imageLength, pendingVersion}, tries, onUpdateProgress);
  updatePercent = -1;

  if (done || tries >= MAX_TRIES) {
    if (!done) {
      logEvent("R4 update: %s dropped after %d tries", pendingVersion, tries);
    }
    pending = false;
    forgetPendingImage();
  }
  updating = false;
  vTaskDelete(nullptr);
}

// Called from the loop: starts a try at the pending image when one is asked and the R4 has settled
static void startPendingUpdate() {
  if (!pending || !startAsked || updating || (int32_t)(millis() - startAtMs) < 0) {
    return;
  }
  if (!r4.isConnected() && !r4.isInBootloader()) {
    return;   // gone again before its settle time: asked again when it comes back
  }
  startAsked = false;
  updating = true;
  setUpdate("starting");
  if (xTaskCreate(updateTask, "r4update", 6144, nullptr, 2, nullptr) != pdPASS) {
    // Nothing was written, no try is counted. Left true, updating would also refuse the update of the bridge itself, its repair.
    setUpdate("not started: no memory (still pending, tried when the R4 comes back, or send the update again)");
    updating = false;
  }
}

// Called from the loop: the R4 is asked its version once it has settled after it connected (a firmware without v answers nothing)
static void askVersion() {
  if (versionAsked || updating || (int32_t)(millis() - askVersionAtMs) < 0 || !r4.isConnected()) {
    return;
  }
  versionAsked = true;
  writeToR4("v\n");
}

// ---------------------------------------------------------------- Web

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

// The performance line (command p) is complete on its line "PERF ...", the temperature (command h) on its line "HEAT ...", ended.
// Anywhere in the answer: the R4 may say something else first (TARE, NEWSHOT, the lines of a test that runs).
static bool hasLineStarting(const char *head) {
  const size_t headLength = strlen(head);
  const size_t length = answerLength;
  size_t lineStart = 0;
  for (size_t i = 0; i < length; i++) {
    if (answer[i] != '\n') {
      continue;
    }
    if (i - lineStart >= headLength && memcmp(answer + lineStart, head, headLength) == 0) {
      return true;
    }
    lineStart = i + 1;
  }
  return false;
}

// Every line of the serial console of the R4 may be sent (asked by the user 2026-12-11: b, d, e, v, c ..., w ..., whatever it learns):
// one printable line, not empty. Kind 4 = a free command, its answer ends when the R4 has been quiet for FREE_ANSWER_QUIET_MS.
static const uint32_t FREE_ANSWER_QUIET_MS = 400;
static int commandKind(const char *command) {
  const int known = knownCommandKind(command);
  if (known != 0) {
    return known;
  }
  const size_t length = strlen(command);
  if (length == 0) {
    return 0;
  }
  for (size_t i = 0; i < length; i++) {
    if ((unsigned char)command[i] < 0x20 || (unsigned char)command[i] > 0x7E) {
      return 0;
    }
  }
  return 4;
}

// ---------------------------------------------------------------- Copy of the journal
// The last complete answer to j, so that the journal can still be read when the machine is off. In the PSRAM, and in the flash (a
// restart of the bridge keeps it): the time of the read on the first line (seconds since 1970, 0 if the clock was not set), then the
// text. The flash is written only when the text changed.
static const char *JOURNAL_FILE = "/journal.txt";
static const char *JOURNAL_TEMP_FILE = "/journal.tmp";
static char *journalCopy = nullptr;
static size_t journalCopyLength = 0;
static uint32_t journalCopyTime = 0;

// The time set by NTP, or 0 before it is
static uint32_t clockSeconds() {
  const time_t now = time(nullptr);
  return now > 1700000000 ? (uint32_t)now : 0;
}

static void keepJournal(const char *text, size_t length) {
  if (journalCopy == nullptr) {
    return;
  }
  const uint32_t now = clockSeconds();
  if (length == journalCopyLength && memcmp(journalCopy, text, length) == 0) {
    if (now != 0) {
      journalCopyTime = now;
    }
    return;
  }
  journalCopyTime = now;
  memcpy(journalCopy, text, length);
  journalCopy[length] = '\0';
  journalCopyLength = length;
  if (!flashReady) {
    return;
  }
  // written aside, then renamed: a restart during the write leaves the previous copy
  File file = LittleFS.open(JOURNAL_TEMP_FILE, "w");
  const bool saved = file && file.printf("%lu\n", (unsigned long)journalCopyTime) > 0 &&
                     file.write(reinterpret_cast<const uint8_t *>(journalCopy), length) == length;
  if (file) {
    file.close();
  }
  if (!saved || !LittleFS.rename(JOURNAL_TEMP_FILE, JOURNAL_FILE)) {
    LittleFS.remove(JOURNAL_TEMP_FILE);
    logEvent("Flash: the copy of the journal could not be saved (kept in the PSRAM only)");
  }
}

static void loadJournalCopy() {
  if (!flashReady || journalCopy == nullptr || !LittleFS.exists(JOURNAL_FILE)) {
    return;
  }
  File file = LittleFS.open(JOURNAL_FILE, "r");
  if (!file) {
    return;
  }
  const uint32_t readTime = (uint32_t)strtoul(file.readStringUntil('\n').c_str(), nullptr, 10);
  const size_t length = file.size() - file.position();
  if (length > 0 && length <= ANSWER_SIZE && file.read(reinterpret_cast<uint8_t *>(journalCopy), length) == length) {
    journalCopy[length] = '\0';
    journalCopyLength = length;
    journalCopyTime = readTime;
  }
  file.close();
}

// false without a copy
static bool sendJournalCopy() {
  if (journalCopyLength == 0) {
    return false;
  }
  web.sendHeader("X-Journal-Time", String((unsigned long)journalCopyTime));
  web.sendHeader("Cache-Control", "no-store");
  web.send_P(200, "text/plain", journalCopy);
  return true;
}

// The answer of a quiet read inside what was collected, answer[from..to): the line HEAT of h (kind 5), or the journal from its line
// JOURNAL to its line END (to the end of the text if it was cut before). from == to: there is none.
static void findQuietAnswer(int kind, size_t &from, size_t &to) {
  const size_t length = answerLength;
  from = length;
  to = length;
  bool inJournal = false;
  size_t lineStart = 0;
  for (size_t i = 0; i < length; i++) {
    if (answer[i] != '\n') {
      continue;
    }
    const char *line = answer + lineStart;
    size_t lineLength = i - lineStart;
    if (lineLength > 0 && line[lineLength - 1] == '\r') {
      lineLength--;
    }
    if (kind == 5) {
      if (lineLength >= 5 && memcmp(line, "HEAT ", 5) == 0) {
        from = lineStart;
        to = i + 1;
        return;
      }
    } else if (!inJournal) {
      if (lineLength == 7 && memcmp(line, "JOURNAL", 7) == 0) {
        inJournal = true;
        from = lineStart;
      }
    } else if (lineLength == 3 && memcmp(line, "END", 3) == 0) {
      to = i + 1;
      return;
    }
    lineStart = i + 1;
  }
}

// The end of an answer: nothing is added to it after this. What a quiet read kept from /console and is not its answer goes there
// now, before anything the R4 says next.
static void endAnswer(int kind) {
  xSemaphoreTake(consoleLock, portMAX_DELAY);
  collecting = false;
  if (quietRead) {
    size_t from = 0, to = 0;
    findQuietAnswer(kind, from, to);
    consoleAdd(answer, from);
    consoleAdd(answer + to, answerLength - to);
    quietRead = false;
  }
  // What came after the END of a list (TARE, NEWSHOT) is not part of it: already in /console, and never in the copy of the journal
  const size_t list = kind == 1 ? listLength(answer, answerLength) : 0;
  if (list > 0) {
    answerLength = list;
  }
  answer[answerLength] = '\0';
  xSemaphoreGive(consoleLock);
}

// Sends one command to the R4 and collects its text in `answer` (ended by a zero) until it is complete (see commandKind), the R4
// goes or ANSWER_TIMEOUT_MS. quiet: the answer is not shown in /console (h and j only, see findQuietAnswer()). false: it could not
// be sent.
static bool askR4(const char *command, int kind, bool quiet, bool &complete) {
  char line[48];
  snprintf(line, sizeof(line), "%s\n", command);
  xSemaphoreTake(consoleLock, portMAX_DELAY);
  answerLength = 0;
  quietRead = quiet;
  collecting = true;
  xSemaphoreGive(consoleLock);
  const bool sent = writeToR4(line);
  const uint32_t start = millis();
  complete = false;
  while (sent && r4.isConnected() && millis() - start < ANSWER_TIMEOUT_MS) {
    if (kind == 4) {
      complete = answerLength > 0 && millis() - lastDataMs >= FREE_ANSWER_QUIET_MS;
    } else {
      complete = kind == 5 ? hasLineStarting("HEAT ") : kind == 3 ? hasLineStarting("PERF ") : kind == 2 ? hasReply() : listLength(answer, answerLength) > 0;
    }
    if (complete) {
      break;
    }
    delay(20);
  }
  endAnswer(kind);
  return sent;
}

// Sends one command to the R4 and answers the web with its text: 200, 206 if cut (sent all the same), 503 without the R4, 504 without
// an answer. For j, the kept copy replaces the 503 and the 504. The web is served by the loop only: one command at a time.
static void exchange(const char *command, int kind) {
  const bool journal = strcmp(command, "j") == 0;
  if (!r4.isConnected()) {
    if (journal && sendJournalCopy()) {
      return;
    }
    web.send(503, "text/plain", "The Nano R4 is not connected.\n");
    return;
  }

  bool complete = false;
  const bool sent = askR4(command, kind, kind == 5, complete);   // h is asked every 2 s: not in /console

  if (answerLength == 0) {
    if (journal && sendJournalCopy()) {
      return;
    }
    web.send(504, "text/plain", sent ? "No answer from the Nano R4.\n" : "Could not send to the Nano R4.\n");
    return;
  }
  web.send_P(complete ? 200 : 206, "text/plain", answer);   // a cut answer is still shown, and says so
  if (journal && complete) {
    keepJournal(answer, answerLength);   // after the answer: the flash write takes a moment
  }
}

// Called from the loop: the journal read for the copy alone (the web waits meanwhile, a few seconds; the weights have their task)
static void refreshJournal() {
  if (!journalReads.due(millis()) || updating || !r4.isConnected()) {
    return;
  }
  journalReads.started(millis());
  bool complete = false;
  askR4("j", 1, true, complete);
  if (complete) {
    keepJournal(answer, answerLength);
    journalReads.succeeded();
  } else if (journalReads.noTryLeft()) {
    logEvent("Journal: the R4 did not send it, the copy is the previous one");
  }
}

// For the handler of a route that makes the machine or the scale act: answers itself when it says no
static bool actionAllowed() {
  const int refusal = actionRefusal(web.method() == HTTP_POST, web.header(ACTION_HEADER).c_str());
  if (refusal == 0) {
    return true;
  }
  if (refusal == 405) {
    web.sendHeader("Allow", "POST");
  }
  web.send(refusal, "text/plain", "Use POST with the header X-Coffee: 1 (an old page or app: reload or update it).\n");
  return false;
}

// POST /send?c=line : sends one console line to the R4 and answers at once (200 "sent", 400 refused, 503 without the R4). What the R4 says
// is read from /console. The same lines as /command accept (commandKind), but nothing is awaited: a test may last minutes.
static void handleSend() {
  if (!actionAllowed()) {
    return;
  }
  const String command = web.arg("c");
  if (command.length() >= 40 || commandKind(command.c_str()) == 0) {
    web.send(400, "text/plain", "Not a console line: one printable line of 1 to 39 characters.\n");
    return;
  }
  if (!r4.isConnected()) {
    web.send(503, "text/plain", "The Nano R4 is not connected.\n");
    return;
  }
  char line[48];
  snprintf(line, sizeof(line), "%s\n", command.c_str());
  const bool sent = writeToR4(line);
  web.send(sent ? 200 : 500, "text/plain", sent ? "sent\n" : "could not send\n");
}

// /console?since=N : the text the R4 said after the byte N (N = the X-Next of the previous answer; without it, nothing: only the position
// to start from). X-Next is the position to ask next. X-Lost is 1 when the ring had already overwritten some of the text asked.
static void handleConsole() {
  String text;
  uint32_t next = 0;
  bool lost = false;
  if (consoleRing != nullptr) {
    xSemaphoreTake(consoleLock, portMAX_DELAY);
    next = consoleTotal;
    if (web.hasArg("since")) {
      uint32_t from = (uint32_t)strtoul(web.arg("since").c_str(), nullptr, 10);
      if (from > next) {
        from = next;   // a position from before a restart of the bridge: from now on
      }
      if (next - from > CONSOLE_SIZE) {
        from = next - CONSOLE_SIZE;
        lost = true;
      }
      text.reserve(next - from);
      for (uint32_t i = from; i < next; i++) {
        text += consoleRing[i % CONSOLE_SIZE];
      }
    }
    xSemaphoreGive(consoleLock);
  }
  web.sendHeader("X-Next", String((unsigned long)next));
  web.sendHeader("X-Lost", lost ? "1" : "0");
  web.sendHeader("Cache-Control", "no-store");
  web.send(200, "text/plain; charset=utf-8", text);
}

// GET /fast : the fast curves kept, newest first, one line each: number of the coffee, its time (seconds since 1970, 0 if the clock was
// not set), size. GET /fast?n=6 : the samples of that coffee, as the R4 printed them.
static void handleFast() {
  FastFile files[FAST_LISTED];
  const int count = listFastFiles(files);
  web.sendHeader("Cache-Control", "no-store");
  if (!web.hasArg("n")) {
    String text;
    uint32_t below = UINT32_MAX;
    for (int left = count; left > 0; left--) {
      int next = -1;
      for (int i = 0; i < count; i++) {
        if (files[i].order < below && (next < 0 || files[i].order > files[next].order)) {
          next = i;
        }
      }
      if (next < 0) {
        break;
      }
      below = files[next].order;
      char line[48];
      snprintf(line, sizeof(line), "%d %lu %lu\n", files[next].number, (unsigned long)files[next].time, (unsigned long)files[next].size);
      text += line;
    }
    web.send(200, "text/plain", text);
    return;
  }
  const String number = web.arg("n");
  for (int i = 0; i < count; i++) {
    if (number != String(files[i].number)) {
      continue;
    }
    char name[64];
    fastFileName(name, sizeof(name), files[i]);
    File file = LittleFS.open(name, "r");
    if (!file) {
      break;
    }
    web.setContentLength(file.size());
    web.send(200, "text/plain", "");
    WiFiClient client = web.client();
    uint8_t piece[1024];
    size_t length;
    while ((length = file.read(piece, sizeof(piece))) > 0 && client.write(piece, length) == length) {
      loopWatch.alive(millis());
    }
    file.close();
    return;
  }
  web.send(404, "text/plain", "No fast curve of that coffee.\n");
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

  // Two groups by processor: the Nano R4 (the coffee machine, on USB) and the ESP32 Bridge (scale, Wi-Fi, the bridge itself).
  // The console of the R4 comes last, at the bottom of the page.
  String page = F("<!DOCTYPE html><meta name=viewport content='width=device-width'><title>Coffee bridge</title>"
                  "<h2>Coffee bridge</h2><p><a href=/>The journal and its curves</a></p>"
                  "<section><h2>Nano R4: the coffee machine (USB)</h2><p>State: <b>");
  page += r4.isConnected() ? F("connected") : r4.isInBootloader() ? F("in its bootloader") : F("absent");
  page += F("</b>, version ");
  page += r4Version;
  if (!r4.isConnected()) {
    page += F(" (last seen)");
  }
  page += F("<br>R4 update: ");
  page += updateText;
  if (updatePercent >= 0) {
    page += ' ';
    page += updatePercent;
    page += '%';
  }
  if (pending) {
    page += F("<br><b>Pending: ");
    page += pendingVersion;
    page += F("</b>, received ");
    page += (unsigned long)((millis() - pendingSinceMs) / 60000);
    page += F(" min ago, ");
    page += tries;
    page += F(" of ");
    page += MAX_TRIES;
    page += F(" tries used");
  }
  page += F("</p>");
  if (pending) {
    page += F("<form method=post action=/update/cancel><button>Cancel the pending update</button></form>");
  }
  page += F("<form method=post action=/update enctype=multipart/form-data><input type=file name=firmware accept=.bin> "
            "<button>Update the R4</button></form></section>");

  // The ESP32 Bridge: the scale it reads, the weights it sends to the R4, its Wi-Fi and its own memory
  page += F("<section><h2>ESP32 Bridge: scale and Wi-Fi</h2><p>Scale: ");
  page += scale;
  page += F("<br>Weights sent to the R4: ");
  page += (unsigned long)weightsSent;
  if (weightsFailed) {
    page += F(" (failed: ");
    page += (unsigned long)weightsFailed;
    page += F(")");
  }
  page += F("</p><p><button onclick=\"fetch('/tare',{method:'POST',headers:{'X-Coffee':'1'},redirect:'manual'}).then(function(){location.reload();})\">Tare</button></p>"
            "<p>Wi-Fi ");
  page += WiFi.RSSI();
  page += F(" dBm<br>Bridge version " BRIDGE_VERSION ", built " __DATE__ " " __TIME__ "<br>Free memory ");
  page += ESP.getFreeHeap();
  // the sizes the chip reports (the flash chip ID, the PSRAM found at boot), not the ones of the build
  page += F(" B<br>Flash ");
  page += ESP.getFlashChipSize() / (1024UL * 1024UL);
  page += F(" MB (chip ID says ");
  uint32_t flashId = 0;
  esp_flash_read_id(nullptr, &flashId);   // JEDEC ID: its low byte is log2 of the size in bytes
  page += (1UL << (flashId & 0x1F)) / (1024UL * 1024UL);
  page += F(" MB, JEDEC ID 0x");
  page += String(flashId, HEX);   // manufacturer, type, size: it names the chip, which decides what its driver can do
  page += F("), PSRAM ");
  page += (ESP.getPsramSize() + 512UL * 1024UL) / (1024UL * 1024UL);   // the heap keeps a little of it: round
  page += F(" MB (free ");
  page += ESP.getFreePsram() / 1024UL;
  page += F(" KB)</p>"
            "<p><a href=/journal>The journal as text</a> | <a href=/log>The event log of the bridge</a> | <a href=/memory>Its memory</a></p></section>");

  // The console of the R4 (at the bottom): one line to /send, the answer under it (the last lines stay, the up arrow gives back the previous line)
  page += F("<section><h2>Console of the Nano R4</h2><form id=cf><input id=ci size=30 maxlength=39 autocomplete=off placeholder='b, p, c zero, g stop...'> "
            "<button>Send</button> <button type=button onclick=\"co.textContent=''\">Clear</button></form>"
            "<pre id=co style='background:#111;color:#ddd;padding:6px;max-height:50vh;overflow:auto;white-space:pre-wrap'></pre><script>"
            "var cf=document.getElementById('cf'),ci=document.getElementById('ci'),co=document.getElementById('co'),h=[],k=0,next=null,busy=false;"
            // everything the R4 says comes by /console, followed from the position of the previous answer (a test of a minute, with silences)
            "function add(t){var near=co.scrollHeight-co.scrollTop-co.clientHeight<40;co.textContent+=t;"
            "if(co.textContent.length>60000)co.textContent=co.textContent.slice(-40000);if(near)co.scrollTop=co.scrollHeight;}"
            "function poll(){if(busy)return;busy=true;fetch('/console'+(next===null?'':'?since='+next)).then(function(r){"
            "var n=r.headers.get('X-Next');return r.text().then(function(t){if(next!==null){"
            "if(r.headers.get('X-Lost')=='1')add('[some text was lost]\\n');if(t)add(t);}next=n;});})"
            ".catch(function(x){}).then(function(){busy=false;});}"
            "setInterval(poll,400);poll();"
            "cf.onsubmit=function(e){e.preventDefault();var c=ci.value.trim();if(!c)return;h.push(c);k=h.length;ci.value='';add('> '+c+'\\n');"
            "fetch('/send?c='+encodeURIComponent(c),{method:'POST',headers:{'X-Coffee':'1'}}).then(function(r){if(r.status!=200)return r.text().then(function(t){add('['+r.status+'] '+t);});})"
            ".catch(function(x){add('[no answer from the bridge]\\n');});};"
            "ci.onkeydown=function(e){if(e.key=='ArrowUp'&&k>0){k--;ci.value=h[k];e.preventDefault();}"
            "else if(e.key=='ArrowDown'&&k<h.length){k++;ci.value=h[k]||'';e.preventDefault();}};"
            "</script>");
  // The commands of the R4 (machine/src/console/SerialConsole.cpp): a click puts the line in the field above
  page += F("<details><summary>Commands</summary><style>#cl td{padding:2px 10px 2px 0;vertical-align:top}#cl code{cursor:pointer;color:#06c}</style>"
            "<table id=cl onclick=\"if(event.target.tagName=='CODE'){ci.value=event.target.textContent;ci.focus();}\">"
            "<tr><td><code>b</code><td>pressure: value, rate, min / max, zero, faults, stored OPV pressure"
            "<tr><td><code>c zero</code><td>pressure zero (empty circuit, no pressure)"
            "<tr><td><code>c opv</code><td>find the OPV pressure (stops at 11.5 bar) - <b>runs the pump</b>"
            "<tr><td><code>c opv 5</code><td>the same, 5 measurements in a row (10 at most), then the mean, min and max - <b>runs the pump</b>"
            "<tr><td><code>c opv 5 save</code><td>the same, and the mean is stored in the EEPROM if all are complete (shown by b) - <b>runs the pump</b>"
            "<tr><td><code>c filter</code><td>pressure filter, valve closed: lag, noise, when Out opens - <b>runs the pump</b>"
            "<tr><td><code>c flow 60</code><td>In against Out, valve closed, 30 s at that pump level - <b>runs the pump</b>"
            "<tr><td><code>c flow 60 scale</code><td>the same, weighed: first put the return hose of the OPV into a container on the scale - <b>runs the pump</b>"
            "<tr><td><code>c flow 60 open</code><td>In against the weight, valve OPEN: no portafilter, a container on the scale under the grouphead - <b>runs the pump</b>"
            "<tr><td><code>c stop</code><td>stops the calibration"
            "<tr><td><code>d</code><td>pump dimmer: I2C, frequency, level, errors"
            "<tr><td><code>e</code><td>encoder push counters (then reset)"
            "<tr><td><code>g start</code><td>start button: starts an extraction, or resumes a paused one; never stops - <b>runs the pump</b>"
            "<tr><td><code>g stop</code><td>ends what runs (extraction, flush, warm up, cooldown, calibration); never starts anything"
            "<tr><td><code>g flush</code><td>flush; in the settings mode: edit / validate the value - <b>runs the pump</b>"
            "<tr><td><code>g warm</code><td>warm up of the cup - <b>runs the pump</b>"
            "<tr><td><code>g defaults</code><td>select button held in the settings mode: the profile takes its default settings"
            "<tr><td><code>g turn 1</code><td>encoder to the right, 1 to 20 detents (<code>g turn -1</code>: to the left)"
            "<tr><td><code>g push</code><td>encoder, short push: tare, choice of the profile"
            "<tr><td><code>g long</code><td>encoder, long push: into the settings mode and out of it"
            "<tr><td><code>g steam 1</code><td>steam switch closed: the steaming mode - <b>heats the boiler</b>"
            "<tr><td><code>g steam 0</code><td>steam switch open: out of it, through the cooldown - <b>runs the pump</b>"
            "<tr><td><code>j</code><td>the journal with its curves (long), until END"
            "<tr><td><code>l</code><td>water level of the tank: sensor, level, distance"
            "<tr><td><code>o 0</code><td>close the valve"
            "<tr><td><code>o 1</code><td>open the valve by hand (at rest only, pump off)"
            "<tr><td><code>p</code><td>loop time (PERF and TASKS lines, then the maxima restart)"
            "<tr><td><code>s</code><td>list of the settings, until END"
            "<tr><td><code>s @3</code><td>list of the settings of profile 3 (0 to 8)"
            "<tr><td><code>s temp 94</code><td>change a setting (<code>s @N name value</code> for a profile), refused during an extraction"
            "<tr><td><code>s @3 defaults 1</code><td>all the settings of profile 3 back to their defaults (the button Reset of the journal page)"
            "<tr><td><td>names and ranges: not listed here, the answer of <code>s</code> gives them (SET name value min max default lowest)"
            "<tr><td><code>v</code><td>version of the R4"
            "<tr><td><code>w 36.5</code><td>a weight of the scale (the bridge sends them itself: not by hand)"
            "</table></details></section>");
  web.send(200, "text/html", page);
}

static const char *UPDATE_USER = "admin";

// The core calls the upload handlers for any other body too (its "raw" mode, an empty body included), and web.upload() is then a null
// reference: reading it restarts the bridge. To ask before web.upload(). The same test as the core's (Parsing.cpp).
// The routes that write (the R4, the APK) want the user UPDATE_USER and the OTA password, by HTTP Digest: the client proves that it
// knows the password (a hash of it with a number of the bridge, good once), the password itself never travels. Basic, which sends
// it as it is, is refused even when right. Only the password is protected: what is sent stays readable on the network.
static bool passwordProven() {
  return web.header("Authorization").startsWith("Digest") && web.authenticate(UPDATE_USER, OTA_PASSWORD);
}

// For the handler that answers the request: asks for the proof (401, with a new number) when it is missing or wrong
static bool updateAllowed() {
  const bool proven = passwordProven();
  web.spendNonce();   // (the pieces of the body are checked before, by passwordProven() alone)
  if (!proven) {
    web.requestAuthentication(DIGEST_AUTH);
  }
  return proven;
}

static bool isMultipart() {
  return web.header("Content-Type").startsWith("multipart/");
}

static void refuseNotMultipart() {
  web.send(415, "text/plain", "Refused, nothing was written: send the file as a multipart form (curl -F name=@file).\n");
}

// The body of POST /update, piece by piece (a multipart form: the file field)
static void handleUpdateUpload() {
  if (!isMultipart()) {
    return;   // answered by handleUpdate()
  }
  loopWatch.alive(millis());
  HTTPUpload &upload = web.upload();
  if (received == nullptr || !passwordProven()) {
    return;
  }
  lastUploadMs = millis() | 1;
  if (upload.status == UPLOAD_FILE_START) {
    receivedLength = 0;
    imageTooBig = false;
    imageComplete = false;
  } else if (upload.status == UPLOAD_FILE_END) {
    imageComplete = true;
  } else if (upload.status == UPLOAD_FILE_ABORTED) {
    web.spendNonce();   // the handler that spends it is not called for a cut upload
    receivedLength = 0;
    imageComplete = false;
  } else if (upload.status == UPLOAD_FILE_WRITE) {
    if (receivedLength + upload.currentSize > IMAGE_SIZE) {
      imageTooBig = true;
    } else {
      memcpy(received + receivedLength, upload.buf, upload.currentSize);
      receivedLength += upload.currentSize;
    }
  }
}

static void sendPendingText(int code, const char *format, ...) __attribute__((format(printf, 2, 3)));
static void sendPendingText(int code, const char *format, ...) {
  char text[200];
  va_list args;
  va_start(args, format);
  vsnprintf(text, sizeof(text), format, args);
  va_end(args);
  web.send(code, "text/plain", text);
}

static void handleUpdate() {
  if (!updateAllowed()) {
    return;
  }
  if (!isMultipart()) {
    refuseNotMultipart();
    return;
  }
  if (updating) {
    imageComplete = false;   // what this request brought is dropped
    web.send(409, "text/plain", "An update is already going on.\n");
    return;
  }
  if (image == nullptr || received == nullptr) {
    web.send(503, "text/plain", "No PSRAM on this board: no room for the firmware.\n");
    return;
  }
  // Only an image whose upload ended in this request: never what an earlier, cut or refused upload left
  const char *wrong = !imageComplete ? "no complete firmware file in the request"
                      : imageTooBig  ? "too big for the Nano R4"
                                     : checkR4Image(received, receivedLength);
  imageComplete = false;
  if (wrong) {
    sendPendingText(400, "Refused, nothing was written: %s.\n", wrong);
    return;
  }

  // The new image becomes the pending one (it replaces one that waited)
  char version[VERSION_SIZE];
  if (!findImageVersion(received, receivedLength, version, sizeof(version))) {
    strcpy(version, "unknown");   // a firmware older than the versions
  }
  if (pending) {
    logEvent("R4 update: %s replaces the pending %s", version, pendingVersion);
  }
  std::swap(image, received);
  imageLength = receivedLength;
  receivedLength = 0;
  strcpy(pendingVersion, version);
  pending = true;
  tries = 0;
  pendingSinceMs = millis();
  savePendingImage();   // about 1 s; before any try starts (the loop starts it)

  // The first line tells the result to tools/check.sh of coffee_screen: STARTED or PENDING
  if (r4.isConnected() || r4.isInBootloader()) {
    startAsked = true;
    startAtMs = millis();
    setUpdate("received, starting");
    sendPendingText(202, "STARTED: update of the Nano R4 to %s started (%u bytes): follow it on /status or /state.\n", version,
                    (unsigned)imageLength);
  } else {
    startAsked = false;
    char text[120];
    snprintf(text, sizeof(text), "pending: %s waits for the R4 (machine off?)", version);
    setUpdate(text);
    sendPendingText(202,
                    "PENDING: update of the Nano R4 to %s (%u bytes): the R4 is absent (machine off?), it is written when it comes "
                    "back. POST /update/cancel to drop it.\n",
                    version, (unsigned)imageLength);
  }
}

static void handleUpdateCancel() {
  if (!updateAllowed()) {
    return;
  }
  if (updating) {
    web.send(409, "text/plain", "The R4 is being written: too late to cancel.\n");
    return;
  }
  if (!pending) {
    web.send(404, "text/plain", "No pending update.\n");
    return;
  }
  pending = false;
  startAsked = false;
  forgetPendingImage();
  char text[120];
  snprintf(text, sizeof(text), "cancelled: %s will not be written", pendingVersion);
  setUpdate(text);
  web.sendHeader("Location", "/status");
  web.send(303, "text/plain", "");
}

// ---------------------------------------------------------------- The phone app, kept in the flash

// One APK: the old one is removed before the new one is written (the partition has no room for two). The MD5 is written last and
// removed first: an APK without it (an upload cut by a restart) is never offered.
static const char *APP_FILE = "/app.apk";
static const size_t APP_ROOM = 3 * 1024 * 1024;   // made free for an upload, its size not being known yet
static const char *APP_MD5_FILE = "/app.md5";
static char appMd5[33] = "";   // "" = no app kept
static File appUpload;
static MD5Builder appDigest;
static const char *appWrong = nullptr;
static bool appStarted = false;    // the request began to replace the APK kept (UPLOAD_FILE_START accepted)
static bool appComplete = false;

static void forgetApp() {
  appMd5[0] = '\0';
  LittleFS.remove(APP_MD5_FILE);
  LittleFS.remove(APP_FILE);
}

static void loadApp() {
  if (!flashReady || !LittleFS.exists(APP_MD5_FILE) || !LittleFS.exists(APP_FILE)) {
    return;
  }
  File file = LittleFS.open(APP_MD5_FILE, "r");
  const String md5 = file ? file.readStringUntil('\n') : String();
  if (file) {
    file.close();
  }
  if (md5.length() == 32) {
    strcpy(appMd5, md5.c_str());
  }
}

// The body of POST /app, piece by piece, straight to the flash
static void handleAppUpload() {
  if (!isMultipart()) {
    return;   // answered by handleApp()
  }
  loopWatch.alive(millis());
  HTTPUpload &upload = web.upload();
  if (!flashReady || updating || !passwordProven()) {
    return;
  }
  lastUploadMs = millis() | 1;
  if (upload.status == UPLOAD_FILE_START) {
    forgetApp();
    appStarted = true;
    appComplete = false;
    appWrong = nullptr;
    appDigest.begin();
    makeRoom(APP_ROOM);
    appUpload = LittleFS.open(APP_FILE, "w");
    if (!appUpload) {
      appWrong = "the flash could not be written";
    }
  } else if (!appStarted) {
    return;   // the file began while the R4 was being written: its end is no APK
  } else if (upload.status == UPLOAD_FILE_WRITE) {
    if (appWrong == nullptr && upload.totalSize == 0 && (upload.currentSize < 2 || memcmp(upload.buf, "PK", 2) != 0)) {
      appWrong = "not an APK";
    }
    if (appWrong == nullptr) {
      if (appUpload.write(upload.buf, upload.currentSize) != upload.currentSize) {
        appWrong = "too big for the flash of the bridge";
      }
      appDigest.add(upload.buf, upload.currentSize);
    }
  } else if (upload.status == UPLOAD_FILE_END) {
    if (appUpload) {
      appUpload.close();
    }
    // The last bytes are only written by close(), which tells no error: the size kept does
    File kept = LittleFS.open(APP_FILE, "r");
    if (appWrong == nullptr && (!kept || kept.size() != upload.totalSize)) {
      appWrong = "too big for the flash of the bridge";
    }
    appComplete = true;
  } else if (upload.status == UPLOAD_FILE_ABORTED) {
    web.spendNonce();   // the handler that spends it is not called for a cut upload
    if (appUpload) {
      appUpload.close();
    }
    forgetApp();
    appStarted = false;
    appComplete = false;
  }
}

static void handleApp() {
  if (!updateAllowed()) {
    return;
  }
  if (!isMultipart()) {
    refuseNotMultipart();   // the APK kept stays
    return;
  }
  if (updating) {
    web.send(409, "text/plain", "The R4 is being written: try again.\n");
    return;
  }
  const char *wrong = !flashReady ? "no file system on this bridge" : !appComplete ? "no complete APK in the request" : appWrong;
  const bool replaced = appStarted;
  appStarted = false;
  appComplete = false;
  if (wrong == nullptr) {
    appDigest.calculate();
    const String md5 = appDigest.toString();
    File file = LittleFS.open(APP_MD5_FILE, "w");
    if (file && file.print(md5) == md5.length()) {
      strcpy(appMd5, md5.c_str());
    } else {
      wrong = "the flash could not be written";
    }
    if (file) {
      file.close();
    }
  }
  if (wrong) {
    if (replaced) {   // otherwise the APK kept is still whole
      forgetApp();
    }
    sendPendingText(400, "Refused: %s.\n", wrong);
    return;
  }
  logEvent("App: a new APK is kept (%.8s)", appMd5);
  sendPendingText(200, "OK %s\n", appMd5);
}

static void handleAppDownload() {
  File file = appMd5[0] ? LittleFS.open(APP_FILE, "r") : File();
  if (!file) {
    web.send(404, "text/plain", "No app kept by the bridge.\n");
    return;
  }
  // Not web.streamFile(): on a weak Wi-Fi the 3 MB take longer than the loop watch allows without a sign of life
  web.setContentLength(file.size());
  web.send(200, "application/vnd.android.package-archive", "");
  WiFiClient client = web.client();
  uint8_t piece[1024];
  size_t length;
  while ((length = file.read(piece, sizeof(piece))) > 0 && client.write(piece, length) == length) {
    loopWatch.alive(millis());
  }
  file.close();
}

// POST /tare. 303: the tare is ASKED (the scale task sends it); 503: the scale is not connected
static void handleTare() {
  if (!actionAllowed()) {
    return;
  }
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

// POST /command?c=s%20@2 : a console command of the phone app, answered with the text of the R4
static void handleCommand() {
  if (!actionAllowed()) {
    return;
  }
  const String command = web.arg("c");
  const int kind = command.length() < 40 ? commandKind(command.c_str()) : 0;
  if (kind == 0) {
    web.send(400, "text/plain", "Not a console line: one printable line of 1 to 39 characters.\n");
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
  char pendingJson[VERSION_SIZE + 2];
  if (pending) {
    snprintf(pendingJson, sizeof(pendingJson), "\"%s\"", pendingVersion);
  } else {
    strcpy(pendingJson, "null");
  }
  // The versions (letters, digits and " .:+_-" only: no escaping needed). r4Version is the last one seen when "r4" is false.
  char json[860];
  snprintf(json, sizeof(json),
           "{\"r4\":%s,\"bootloader\":%s,\"scale\":\"%s\",\"grams\":%s,\"battery\":%d,\"weightsSent\":%lu,\"weightsFailed\":%lu,"
           "\"rssi\":%d,\"usb\":\"%s\",\"updating\":%s,\"update\":\"%s\",\"updatePercent\":%d,"
           "\"bridgeVersion\":\"%s\",\"r4Version\":\"%s\",\"pending\":%s,\"pendingMinutes\":%ld,\"pendingTries\":%d,\"appMd5\":\"%s\"}",
           r4.isConnected() ? "true" : "false", r4.isInBootloader() ? "true" : "false", TimemoreDot::stateName(dot.state()), grams,
           connected ? dot.batteryPercent() : -1, (unsigned long)weightsSent, (unsigned long)weightsFailed, (int)WiFi.RSSI(),
           r4.status(), updating ? "true" : "false", updateText, (int)updatePercent, BRIDGE_VERSION, r4Version, pendingJson,
           pending ? (long)((millis() - pendingSinceMs) / 60000) : -1L, pending ? tries : 0, appMd5);
  web.sendHeader("Cache-Control", "no-store");
  web.send(200, "application/json", json);
}

// ---------------------------------------------------------------- Event log: watching and page

// Called from the loop: the changes that no callback tells (the R4 on the USB, the signal, the memory)
static void watchEvents() {
  static uint32_t lastMs = 0;
  if (millis() - lastMs < 500) {
    return;
  }
  lastMs = millis();

  static bool first = true;
  static bool r4Was = false, bootloaderWas = false;
  static char statusWas[64] = "";
  const bool r4Now = r4.isConnected();
  const bool bootloaderNow = r4.isInBootloader();
  if (first || r4Now != r4Was || bootloaderNow != bootloaderWas) {
    logEvent("USB: Nano R4 %s", r4Now ? "connected" : bootloaderNow ? "in its bootloader" : "gone");
    if (r4Now && !r4Was) {
      strcpy(r4Version, "unknown");   // until it answers v (an older firmware never does)
      versionAsked = false;
      askVersionAtMs = millis() + 2000;
      // the journal too, after v; at the start of the bridge, once NTP had the time to set the clock that dates the copy
      journalReads.askAt(max(millis() + 5000, 30000UL));
    }
    // The R4 appears (the machine is switched on): the pending image is tried. Not while a try runs: the R4 comes and goes then.
    if ((r4Now || bootloaderNow) && !r4Was && !bootloaderWas && pending && !updating) {
      startAsked = true;
      startAtMs = millis() + SETTLE_MS;
      logEvent("R4 update: the R4 is back, %s written in %lu s", pendingVersion, (unsigned long)(SETTLE_MS / 1000));
    }
    r4Was = r4Now;
    bootloaderWas = bootloaderNow;
  }
  const char *status = r4.status();   // the text of the USB host: why it does not connect, the errors
  if (strncmp(status, statusWas, sizeof(statusWas) - 1) != 0) {   // a longer text is compared on what is kept: no line each pass
    strncpy(statusWas, status, sizeof(statusWas) - 1);
    logEvent("USB: %s", status);
  }

  // The signal: one line when it gets weak, one when it is back (two thresholds, so that it does not flap)
  static bool weak = false;
  if (WiFi.status() == WL_CONNECTED) {
    const int rssi = WiFi.RSSI();
    if (!weak && rssi < -82) {
      weak = true;
      logEvent("Wi-Fi: weak signal %d dBm", rssi);
    } else if (weak && rssi > -76) {
      weak = false;
      logEvent("Wi-Fi: signal back to %d dBm", rssi);
    }
  }

  static bool lowMemory = false;
  const uint32_t freeNow = ESP.getFreeHeap();
  if (!lowMemory && freeNow < 30000) {
    lowMemory = true;
    logEvent("Memory: only %lu B free", (unsigned long)freeNow);
  } else if (lowMemory && freeNow > 45000) {
    lowMemory = false;
    logEvent("Memory: back to %lu B free", (unsigned long)freeNow);
  }
  first = false;
}

// Adds this start to the list and writes it: one write of the flash per start
static void recordStart() {
  const esp_reset_reason_t reason = esp_reset_reason();
  BootHistory::Entry entry = {};
  bool frozen;
  runTrace.take(reason != ESP_RST_POWERON, entry.previousSeconds, frozen);
  entry.reason = (uint8_t)reason;
  entry.frozen = reason == ESP_RST_SW && frozen;
  entry.date = clockSeconds();   // the clock goes on through a software reset or a crash; after a power cut it is not known yet
  Preferences store;
  const bool opened = store.begin("boots", false);
  if (opened) {
    uint8_t block[sizeof(BootHistory)];   // 1.2 KB of the 8 KB of stack
    const size_t length = store.getBytesLength("history");
    if (length == sizeof(block) && store.getBytes("history", block, length) == length) {
      bootHistory.load(block, length);
    }
  }
  bootHistory.add(entry, BRIDGE_VERSION);
  if (!opened || store.putBytes("history", &bootHistory, sizeof(bootHistory)) != sizeof(bootHistory)) {
    logEvent("Flash: the list of the starts could not be saved");
  }
  if (opened) {
    store.end();
  }
}

// The list, oldest first
static void addStarts(String &text) {
  text += "Last starts (kept in flash, also through a power cut):\n";
  for (size_t i = 0; i < bootHistory.size(); i++) {
    const BootHistory::Entry &entry = bootHistory.get(i);
    char date[24] = "";
    if (entry.date != 0) {
      const time_t at = entry.date;
      struct tm utc;
      gmtime_r(&at, &utc);
      strftime(date, sizeof(date), "%Y-%m-%d %H:%M UTC", &utc);
    }
    char line[BootHistory::LINE_SIZE];
    BootHistory::format(line, sizeof(line), entry, resetReasonName((esp_reset_reason_t)entry.reason), date);
    text += line;
    text += '\n';
  }
  text += '\n';
}

// /log : the starts, then the events, oldest first, with the number of their boot and the uptime of it
static void handleLog() {
  String text;
  text.reserve(10000);
  addStarts(text);
  xSemaphoreTake(eventLock, portMAX_DELAY);
  char head[112];
  snprintf(head, sizeof(head), "Boot %u, uptime %lu s, %lu events since the log was cleared (%u kept)\n", (unsigned)events.boot(),
           (unsigned long)(millis() / 1000), (unsigned long)events.total(), (unsigned)events.size());
  text += head;
  for (size_t i = 0; i < events.size(); i++) {
    EventLog::Entry entry;
    if (events.get(i, entry)) {
      char line[EventLog::TEXT_SIZE + 40];
      snprintf(line, sizeof(line), "boot %u  %9.3f s  %s\n", (unsigned)entry.boot, entry.ms / 1000.0f, entry.text);
      text += line;
    }
  }
  xSemaphoreGive(eventLock);
  web.sendHeader("Cache-Control", "no-store");
  web.send(200, "text/plain; charset=utf-8", text);
}

// ---------------------------------------------------------------- Memory history (to find a leak)
// One sample every 5 min, the last 24 h, in RAM (lost at a restart), at /memory: the free internal heap, its largest block, and what
// the scale and the R4 were doing then, so that a slow fall can be tied to what ran.
static const uint32_t MEMORY_PERIOD_MS = 5UL * 60UL * 1000UL;
static const size_t MEMORY_SAMPLES = 288;
struct MemorySample {
  uint32_t seconds;
  uint32_t freeHeap;
  uint32_t largestBlock;
  uint32_t freePsram;
  uint8_t scaleState;
  bool r4;
};
static MemorySample memorySamples[MEMORY_SAMPLES];
static size_t memoryCount = 0;   // samples taken since the start; the ring keeps the last MEMORY_SAMPLES

static void sampleMemory() {
  static uint32_t lastMs = 0;
  if (memoryCount > 0 && millis() - lastMs < MEMORY_PERIOD_MS) {
    return;
  }
  lastMs = millis();
  MemorySample &sample = memorySamples[memoryCount % MEMORY_SAMPLES];
  sample.seconds = millis() / 1000;
  sample.freeHeap = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  sample.largestBlock = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
  sample.freePsram = ESP.getFreePsram();
  sample.scaleState = static_cast<uint8_t>(dot.state());
  sample.r4 = r4.isConnected();
  memoryCount++;
}

static void handleMemory() {
  String text;
  text.reserve(20000);
  char line[128];
  snprintf(line, sizeof(line), "Uptime %lu s, free now %lu B, lowest since the start %lu B\nuptime_s free_B largest_B psram_KB r4 scale\n",
           (unsigned long)(millis() / 1000), (unsigned long)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
           (unsigned long)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
  text += line;
  const size_t kept = memoryCount < MEMORY_SAMPLES ? memoryCount : MEMORY_SAMPLES;
  for (size_t i = memoryCount - kept; i < memoryCount; i++) {
    const MemorySample &sample = memorySamples[i % MEMORY_SAMPLES];
    snprintf(line, sizeof(line), "%lu %lu %lu %lu %s %s\n", (unsigned long)sample.seconds, (unsigned long)sample.freeHeap,
             (unsigned long)sample.largestBlock, (unsigned long)(sample.freePsram / 1024UL), sample.r4 ? "yes" : "no",
             TimemoreDot::stateName(static_cast<TimemoreDot::State>(sample.scaleState)));
    text += line;
  }
  web.sendHeader("Cache-Control", "no-store");
  web.send(200, "text/plain; charset=utf-8", text);
}

// ---------------------------------------------------------------- Diagnostic (env esp32s3_bridge_diag)
// The USB port stays a serial line to the PC (no R4): it tells what the Wi-Fi and the scale do.
#if ARDUINO_USB_CDC_ON_BOOT
static void printState() {
  static uint32_t lastMs = 0;
  if (millis() - lastMs < 5000) {
    return;
  }
  lastMs = millis();

  const TimemoreDot::Reading reading = dot.reading();
  Serial.printf("Scale: %s, %.1f g\n", TimemoreDot::stateName(dot.state()), reading.grams);

  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("Connected to %s: http://%s (%d dBm)\n", WiFi.SSID().c_str(), WiFi.localIP().toString().c_str(), (int)WiFi.RSSI());
    return;
  }
  Serial.printf("Not connected (status %d); the networks heard are listed at each scan\n", (int)WiFi.status());
}
#endif

// ---------------------------------------------------------------- Wi-Fi: the network heard best
// WIFI_SSID / WIFI_PASSWORD, plus WIFI_SSID_2 / WIFI_PASSWORD_2 if wifi_secrets.h defines them (WIFI_PASSWORD if no WIFI_PASSWORD_2). No order of preference: at start-up,
// and after 10 s without a connection, the bridge scans and joins the known access point it hears best. While connected, every 5 min,
// and only if the signal is bad (below ROAM_BELOW_DBM), it scans again and moves to a known access point heard ROAM_MARGIN_DB better;
// never while the R4 or the bridge is being updated. A good signal is never left (moving cuts the connections). On a short loss the
// Wi-Fi of the core first retries the same access point by itself.
#if defined(WIFI_SSID_2) && !defined(WIFI_PASSWORD_2)
#define WIFI_PASSWORD_2 WIFI_PASSWORD
#endif
struct KnownNetwork {
  const char *ssid;
  const char *password;
};
static const KnownNetwork knownNetworks[] = {
  {WIFI_SSID, WIFI_PASSWORD},
#ifdef WIFI_SSID_2
  {WIFI_SSID_2, WIFI_PASSWORD_2},
#endif
};
static constexpr size_t KNOWN_NETWORKS = sizeof(knownNetworks) / sizeof(knownNetworks[0]);
static const uint32_t ROAM_CHECK_MS = 5UL * 60 * 1000;
static const int ROAM_BELOW_DBM = -75;
static const int ROAM_MARGIN_DB = 10;

// The preferred access point, kept from one start to the next (NVS): the one last connected to. The join does not leave it for the one
// heard best unless the rule of the roaming says so: it is heard below ROAM_BELOW_DBM and another is at least ROAM_MARGIN_DB better.
static uint8_t preferredBssid[6] = {0};   // all zero: none yet

static void loadPreferredAp() {
  Preferences store;
  if (store.begin("wifi", true)) {
    store.getBytes("bssid", preferredBssid, sizeof(preferredBssid));
    store.end();
  }
}

static void savePreferredAp(const uint8_t *bssid) {
  if (bssid == nullptr || memcmp(bssid, preferredBssid, sizeof(preferredBssid)) == 0) {
    return;   // written only when it changes
  }
  memcpy(preferredBssid, bssid, sizeof(preferredBssid));
  Preferences store;
  if (store.begin("wifi", false)) {
    store.putBytes("bssid", preferredBssid, sizeof(preferredBssid));
    store.end();
  }
}

// Not a good time to move: the R4 or the bridge is being updated, or an image is being uploaded
static bool wifiBusy() {
  const uint32_t upload = lastUploadMs;
  return updating || bridgeOtaRunning || (upload != 0 && millis() - upload < 60000);
}

// The scans that find nothing better, counted and not written each time (RoamRepeats.h)
static RoamRepeats roamRepeats;
static volatile bool wifiDropped = false;   // set by the Wi-Fi task: a loss, also one the loop has not seen

static void logRoamCount(uint32_t count, uint32_t sinceMs) {
  if (count > 0) {
    logEvent("Wi-Fi: %lu more scans found nothing better in %lu h %02lu min", (unsigned long)count,
             (unsigned long)(sinceMs / 3600000), (unsigned long)(sinceMs / 60000 % 60));
  }
}

// Something else happened: what was counted is written, and the next scan is written in full
static void endRoamRepeats() {
  uint32_t sinceMs;
  const uint32_t count = roamRepeats.end(millis(), sinceMs);
  logRoamCount(count, sinceMs);
}

static void keepWifi() {
  enum Scan { NONE, TO_JOIN, TO_ROAM };
  static Scan scan = NONE;
  static uint32_t lostSinceMs = 0;     // 0: connected
  static uint32_t lastTryMs = 0;       // 0: nothing tried yet (start-up)
  static uint32_t lastRoamCheckMs = 0; // 0: not connected yet (the first check is 5 min after the connection)
  static bool preferredTried = false;  // the preferred one was asked and has not connected yet: the next try takes the best
  static int roamRssi = 0;             // the bad signal that started the scan to roam
  const uint32_t now = millis();
  if (wifiDropped) {
    wifiDropped = false;
    endRoamRepeats();
  }
  if (scan == NONE) {
    if (WiFi.status() == WL_CONNECTED) {
      lostSinceMs = 0;
      preferredTried = false;
      if (lastRoamCheckMs == 0) {
        savePreferredAp(WiFi.BSSID());   // the one connected to, at each new connection
        lastRoamCheckMs = now | 1;
      }
      if (now - lastRoamCheckMs < ROAM_CHECK_MS) {
        return;
      }
      lastRoamCheckMs = now | 1;
      const int rssi = WiFi.RSSI();
      if (rssi >= ROAM_BELOW_DBM || wifiBusy()) {
        return;
      }
      if (WiFi.scanNetworks(true) != WIFI_SCAN_FAILED) {   // asynchronous, and the connection stays up during it
        scan = TO_ROAM;
        roamRssi = rssi;   // written with the result of the scan, if that one is written
      }
      return;
    }
    lastRoamCheckMs = 0;
    if (lostSinceMs == 0) {
      lostSinceMs = now | 1;
    }
    const bool due = lastTryMs == 0 || (now - lostSinceMs >= 10000 && now - lastTryMs >= 20000);
    if (!due) {
      return;
    }
    lastTryMs = now | 1;
    WiFi.disconnect();
    if (WiFi.scanNetworks(true) == WIFI_SCAN_FAILED) {   // asynchronous: the web server and the R4 keep running
      logEvent("Wi-Fi: scan failed, joining %s", knownNetworks[0].ssid);
      WiFi.begin(knownNetworks[0].ssid, knownNetworks[0].password);
      return;
    }
    scan = TO_JOIN;
    return;
  }
  const int count = WiFi.scanComplete();
  if (count == WIFI_SCAN_RUNNING) {
    return;
  }
  const bool roaming = scan == TO_ROAM;
  scan = NONE;
  lastTryMs = millis() | 1;

  // The known access point heard best, and the one in use (when roaming)
  uint8_t currentBssid[6] = {0};
  // No BSSID: the link just dropped, and WiFi.status() is late to say so
  const uint8_t *bssid = WiFi.BSSID();
  const bool connected = WiFi.status() == WL_CONNECTED && bssid != nullptr;
  if (connected) {
    memcpy(currentBssid, bssid, 6);
  }
  int currentRssi = connected ? WiFi.RSSI() : -1000;
  int best = -1;
  int bestRssi = -1000;
  int32_t bestChannel = 0;
  uint8_t bestBssid[6] = {0};
  int preferred = -1;   // the preferred access point, if this scan heard it
  int preferredRssi = -1000;
  int32_t preferredChannel = 0;
  for (int i = 0; i < count; i++) {
#if ARDUINO_USB_CDC_ON_BOOT
    Serial.printf("  %-32s channel %2d  %4d dBm\n", WiFi.SSID(i).c_str(), (int)WiFi.channel(i), (int)WiFi.RSSI(i));
#endif
    if (connected && memcmp(WiFi.BSSID(i), currentBssid, 6) == 0) {
      currentRssi = WiFi.RSSI(i);   // measured with the others
    }
    for (size_t k = 0; k < KNOWN_NETWORKS; k++) {
      if (WiFi.SSID(i) != knownNetworks[k].ssid) {
        continue;
      }
      if (memcmp(WiFi.BSSID(i), preferredBssid, 6) == 0) {
        preferred = (int)k;
        preferredRssi = WiFi.RSSI(i);
        preferredChannel = WiFi.channel(i);
      }
      if (WiFi.RSSI(i) > bestRssi) {
        best = (int)k;
        bestRssi = WiFi.RSSI(i);
        bestChannel = WiFi.channel(i);
        memcpy(bestBssid, WiFi.BSSID(i), 6);
      }
    }
  }

  // A scan to roam that finds nothing better is written the first time only; any other scan is written, and ends the series
  bool write = true;
  if (roaming && connected && best >= 0 && (memcmp(bestBssid, currentBssid, 6) == 0 || bestRssi < currentRssi + ROAM_MARGIN_DB)) {
    uint32_t repeats, sinceMs;
    const RoamRepeats::Line line = roamRepeats.stayed(millis(), repeats, sinceMs);
    write = line == RoamRepeats::WRITE;
    if (line == RoamRepeats::SUMMARY) {
      logRoamCount(repeats, sinceMs);
    }
  } else {
    endRoamRepeats();
  }
  if (write) {
    if (roaming) {
      logEvent("Wi-Fi: bad signal %d dBm, looking for a better access point", roamRssi);
    }
    // every access point of a known network goes into the log, before what is done with the choice made among them
    bool heard[KNOWN_NETWORKS] = {};
    for (int i = 0; i < count; i++) {
      for (size_t k = 0; k < KNOWN_NETWORKS; k++) {
        if (WiFi.SSID(i) != knownNetworks[k].ssid) {
          continue;
        }
        heard[k] = true;
        logEvent("Wi-Fi: heard %s %d dBm, channel %d%s", knownNetworks[k].ssid, (int)WiFi.RSSI(i), (int)WiFi.channel(i),
                 connected && memcmp(WiFi.BSSID(i), currentBssid, 6) == 0 ? " (in use)" : "");
      }
    }
    for (size_t k = 0; k < KNOWN_NETWORKS; k++) {
      if (!heard[k]) {
        logEvent("Wi-Fi: %s not heard", knownNetworks[k].ssid);
      }
    }
  }
  WiFi.scanDelete();

  if (roaming) {
    if (!connected) {
      return;   // lost during the scan: the loss path joins the best one
    }
    if (best < 0 || memcmp(bestBssid, currentBssid, 6) == 0 || bestRssi < currentRssi + ROAM_MARGIN_DB || wifiBusy()) {
      if (write) {
        logEvent("Wi-Fi: staying on %s (%d dBm), nothing heard %d dB better", WiFi.SSID().c_str(), currentRssi, ROAM_MARGIN_DB);
      }
      return;
    }
    logEvent("Wi-Fi: moving from %s (%d dBm) to %s (%d dBm)", WiFi.SSID().c_str(), currentRssi, knownNetworks[best].ssid, bestRssi);
    WiFi.disconnect();
    WiFi.begin(knownNetworks[best].ssid, knownNetworks[best].password, bestChannel, bestBssid);
    return;
  }
  if (best < 0) {
    logEvent("Wi-Fi: no known network heard (%d seen), trying %s", count, knownNetworks[0].ssid);
    WiFi.begin(knownNetworks[0].ssid, knownNetworks[0].password);
    return;
  }
  if (preferred >= 0 && !preferredTried && (preferredRssi >= ROAM_BELOW_DBM || bestRssi < preferredRssi + ROAM_MARGIN_DB)) {
    preferredTried = true;
    logEvent("Wi-Fi: joining %s, preferred (%d dBm)", knownNetworks[preferred].ssid, preferredRssi);
    WiFi.begin(knownNetworks[preferred].ssid, knownNetworks[preferred].password, preferredChannel, preferredBssid);
    return;
  }
  preferredTried = false;
  logEvent("Wi-Fi: joining %s, heard best (%d dBm)", knownNetworks[best].ssid, bestRssi);
  WiFi.begin(knownNetworks[best].ssid, knownNetworks[best].password, bestChannel, bestBssid);
}

// ---------------------------------------------------------------- Frozen loop

// An upload whose sender goes silent holds loop() inside the web server of the core, for hours or for ever (Parsing.cpp: it waits for
// the next byte, or reads empty lines without end). Nothing else then works: no page, no update of the bridge, no keepWifi(). Only a
// restart gets out of it. The time spent writing the R4 or updating the bridge does not count: no restart in the middle of a write.
static void loopWatchTask(void *) {
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(1000));
    runTrace.running((uint32_t)(esp_timer_get_time() / 1000000));   // not millis(): it goes back to 0 after 49 days
    if (updating || bridgeOtaRunning) {
      loopWatch.alive(millis());
    } else if (loopWatch.frozen(millis())) {
      logEvent("Loop frozen for 60 s (an upload cut?): the bridge restarts");
      runTrace.frozen = RunTrace::FROZEN;
      ESP.restart();
    }
  }
}

// ----------------------------------------------------------------

void setup() {
  r4WriteLock = xSemaphoreCreateMutex();
  eventLock = xSemaphoreCreateMutex();
  consoleLock = xSemaphoreCreateMutex();
  consoleRing = static_cast<char *>(psramFound() ? ps_malloc(CONSOLE_SIZE) : malloc(CONSOLE_SIZE));
  const bool kept = events.begin(eventStorage, sizeof(eventStorage));
  logEvent("Boot %u: %s%s", (unsigned)events.boot(), resetReasonName(esp_reset_reason()), kept ? "" : " (log was empty)");
  recordStart();   // early: a crash later in setup() is then in the list too
  answer = static_cast<char *>(psramFound() ? ps_malloc(ANSWER_SIZE + 1) : malloc(ANSWER_SIZE + 1));
  image = static_cast<uint8_t *>(psramFound() ? ps_malloc(IMAGE_SIZE) : nullptr);   // no PSRAM: no update (too big for the RAM)
  received = static_cast<uint8_t *>(psramFound() ? ps_malloc(IMAGE_SIZE) : nullptr);
  flashReady = LittleFS.begin(true);   // the spiffs partition; formatted at the first start (a few seconds)
  if (!flashReady) {
    logEvent("Flash: no file system, a pending update is lost if the bridge restarts");
  }
  loadPendingImage();
  loadApp();
  journalCopy = static_cast<char *>(psramFound() ? ps_malloc(ANSWER_SIZE + 1) : nullptr);   // no PSRAM: no copy
  loadJournalCopy();
  if (psramFound()) {   // no PSRAM: no fast curves
    fastCurve.begin(static_cast<char *>(ps_malloc(FAST_SIZE)), static_cast<char *>(ps_malloc(FAST_SIZE)), FAST_SIZE);
  }
  logEvent("Bridge version " BRIDGE_VERSION);

#if ARDUINO_USB_CDC_ON_BOOT
  Serial.begin(115200);
#else
  r4.setDfuProduct(R4_BOOTLOADER);
  r4.begin(R4_VENDOR, R4_PRODUCT, onR4Data);
#endif

  WiFi.onEvent([](arduino_event_id_t event, arduino_event_info_t info) {   // runs in the Wi-Fi task
    switch (event) {
      case ARDUINO_EVENT_WIFI_STA_CONNECTED:
        logEvent("Wi-Fi: associated, channel %d", (int)info.wifi_sta_connected.channel);
        break;
      case ARDUINO_EVENT_WIFI_STA_GOT_IP:
        logEvent("Wi-Fi: got %s (%d dBm)", IPAddress(info.got_ip.ip_info.ip.addr).toString().c_str(), (int)WiFi.RSSI());
        break;
      case ARDUINO_EVENT_WIFI_STA_LOST_IP:
        logEvent("Wi-Fi: lost its IP address");
        break;
      case ARDUINO_EVENT_WIFI_STA_DISCONNECTED: {
        wifiDropped = true;
        static uint32_t lastMs = 0;
        static uint32_t suppressed = 0;
        if (lastMs != 0 && millis() - lastMs < 10000) {   // a lost access point is retried every second: not a line each time
          suppressed++;
          break;
        }
        lastMs = millis();
        const int reason = (int)info.wifi_sta_disconnected.reason;
        logEvent("Wi-Fi: disconnected, reason %d %s (+%lu repeats)", reason, wifiReasonName(reason), (unsigned long)suppressed);
        suppressed = 0;
        break;
      }
      default: break;
    }
  });
  dot.setLog(&scaleLog);
  WiFi.setHostname(HOST_NAME);
  loadPreferredAp();
  WiFi.mode(WIFI_STA);
  // joined by keepWifi() from the loop: the known network heard best; the core then reconnects by itself after a short loss

  configTime(0, 0, "pool.ntp.org", "time.google.com");   // UTC, to date the copy of the journal

  dot.begin();   // never a tare on connection: the R4 takes the weight at the start of the extraction as its zero
  xTaskCreate(scaleTask, "scale", 8192, nullptr, 3, nullptr);
  xTaskCreate(weightTask, "weights", 4096, nullptr, 4, nullptr);

  ArduinoOTA.setHostname(HOST_NAME);      // also starts the .local name
  ArduinoOTA.setPassword(OTA_PASSWORD);
  ArduinoOTA.onStart([] { bridgeOtaRunning = true; });
  ArduinoOTA.onEnd([] { bridgeOtaRunning = false; });
  ArduinoOTA.onError([](ota_error_t) { bridgeOtaRunning = false; });
  ArduinoOTA.begin();
  MDNS.addService("http", "tcp", 80);

  web.on("/", handlePage);
  web.on("/status", handleStatus);
  web.on("/journal", handleJournal);
  web.on("/command", handleCommand);
  web.on("/send", handleSend);
  web.on("/console", handleConsole);
  web.on("/fast", HTTP_GET, handleFast);
  web.on("/state", handleState);
  web.on("/log", handleLog);
  web.on("/memory", handleMemory);
  web.on("/tare", handleTare);
  web.on("/update", HTTP_POST, handleUpdate, handleUpdateUpload);
  web.on("/update/cancel", HTTP_POST, handleUpdateCancel);
  web.on("/app", HTTP_POST, handleApp, handleAppUpload);
  web.on("/app.apk", HTTP_GET, handleAppDownload);
  static const char *headers[] = {"Content-Type", ACTION_HEADER, "Host"};   // the core keeps only the headers asked for
  web.collectHeaders(headers, 3);
  web.begin();

  // Above the priority of loop() (1): the core reads the empty lines without ever sleeping
  xTaskCreate(loopWatchTask, "loopwatch", 4096, nullptr, 2, nullptr);
}

void loop() {
  loopWatch.alive(millis());
  keepWifi();
#if ARDUINO_USB_CDC_ON_BOOT
  printState();
#endif
  watchEvents();
  sampleMemory();
  startPendingUpdate();
  askVersion();
  saveFastCurve();
  refreshJournal();
  if (!updating) {
    ArduinoOTA.handle();   // never an update of the bridge (and its restart) while it writes the R4
  }
  web.handleClient();
  delay(2);
}
