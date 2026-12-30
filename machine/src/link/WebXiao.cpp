// WebXiao.cpp: see WebXiao.h

#include "WebXiao.h"
#include <Arduino.h>
#include <LittleFS.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include "../../../bridge/src/bridge/ActionRequest.h"
#include "../../../bridge/src/bridge/ConsolePage.h"
#include "../../../bridge/src/bridge/HeaderWaitServer.h"
#include "../../../bridge/src/bridge/HostName.h"
#include "../../../bridge/src/bridge/LoopWatch.h"
#include "../Version.h"
#include "../console/LateLine.h"
#include "../core/storage/Journal.h"
#include "CommandAnswer.h"
#include "HandOver.h"
#include "HeldServer.h"
#include "LogXiao.h"
#include "ProfilesXiao.h"
#include "ScaleXiao.h"
#include "Secrets.h"
#include "UpdatesXiao.h"
#include "WifiXiao.h"
#include "page_generated.h"   // tools/embed_page.py

static const uint32_t WEB_STACK_BYTES = 12288;
static const UBaseType_t WEB_PRIORITY = 1;      // the lowest one above idle: the radio and the scale come first
static const UBaseType_t WATCH_PRIORITY = 2;    // above the server, which can read empty lines without ever sleeping
static const BaseType_t LINK_CORE = 0;          // never the core of the machine

static const uint32_t SEND_MAX_MS = 60000;      // one answer: a client that takes it slower than that is left, the others wait behind it

static LoopWatch webWatch;   // the server advances
static HeldServer held;      // ...and how long a request may have waited

// As the one of the bridge: every route wants a name of the machine in the header Host, an answer is sent by pieces, each a sign of life (the core gives up a
// browser that takes nothing for 10 s), and a request is read once its headers are all there (HeaderWaitServer.h)
class PieceWebServer : public HeaderWaitServer {
  public:
    using HeaderWaitServer::HeaderWaitServer;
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
          webWatch.alive(millis());   // (dropped, but the server is not frozen)
        }
      });
    }

    // No request in progress, and no client waiting
    bool idle() { return _currentStatus == HC_NONE && !_server.hasClient(); }

    // The number given with the last 401 is good for ONE request: an answer caught on the network cannot be sent again
    void spendNonce() { _snonce = ""; }

  protected:
    size_t _currentClientWrite(const char *data, size_t length) override {
      static const size_t PIECE = 1024;
      size_t sent = 0;
      const uint32_t from = millis();
      while (sent < length && millis() - from < SEND_MAX_MS) {
        const size_t piece = min(length - sent, PIECE);
        const size_t taken = _currentClient.write(data + sent, piece);
        sent += taken;
        if (taken < piece) {
          break;
        }
        webWatch.alive(millis());
      }
      return sent;
    }
    size_t _currentClientWrite_P(PGM_P data, size_t length) override { return _currentClientWrite(data, length); }

  private:
    bool hostKnown() { return hostIsBridge(header("Host").c_str(), LINK_HOST_NAME); }

    // Answers itself when it says no; the name received is not repeated
    bool hostAllowed() {
      if (hostKnown()) {
        return true;
      }
      send(403, "text/plain", "Not a name of the coffee machine: use http://" LINK_HOST_NAME ".local or http://" + WiFi.localIP().toString() + "\n");
      return false;
    }
};
static PieceWebServer web(80);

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

// The same, for what must be done now or never: a request that waited behind a long one is refused, its sender may have given up
static bool stillWanted() {
  if (!held.late(millis())) {
    return true;
  }
  web.send(503, "text/plain", "Not done: the server was busy for too long before this request. Send it again.\n");
  return false;
}

// ---------------------------------------------------------------- The console

static const size_t ANSWER_BYTES = 320 * 1024;      // the journal with 50 curves of the longest coffee, 260 KB; in the PSRAM
static const uint32_t ANSWER_TIMEOUT_MS = 10000;
static const uint32_t TAKEN_TIMEOUT_MS = 6000;      // the loop reads the line in its next pass, but waits 5 s for one half typed on the USB port
static const size_t CONSOLE_SHOWN_BYTES = 16 * 1024;   // what /console goes back to: that of the bridge
static char *answerText = nullptr;

// The line is in the hands of the loop, or it will never be
static bool sendLine(const char *line) {
  if (!lineMailbox.post(line)) {
    return false;
  }
  const uint32_t start = millis();
  while (!lineMailbox.taken()) {
    if (millis() - start >= TAKEN_TIMEOUT_MS && lineMailbox.cancel()) {
      return false;
    }
    delay(2);
  }
  return true;
}

// Sends a console line and answers the web with what the console says: 200, 206 if cut, 503 when the machine does not take it, 504 without an answer
static void exchange(const char *line, int kind) {
  if (kind == 5) {   // h, every 2 s: from the word the loop keeps up to date, with the same text, so that it does not fill the console
    char heat[32];
    machineWord.heat(heat, sizeof(heat) - 1);
    strcat(heat, "\n");
    web.send(200, "text/plain", heat);
    return;
  }
  if (!consoleRing.ready() || answerText == nullptr) {
    web.send(503, "text/plain", "No memory for an answer on this board.\n");
    return;
  }

  bool complete = false;
  size_t length = 0;
  for (int tries = 0; tries < 2; tries++) {
    CommandAnswer answer(kind, answerText, ANSWER_BYTES);
    uint32_t from = consoleRing.total();
    if (!sendLine(line)) {
      web.send(503, "text/plain", "The machine does not take the line.\n");
      return;
    }
    const uint32_t start = millis();
    complete = false;
    while (!complete && millis() - start < ANSWER_TIMEOUT_MS) {
      delay(10);
      static char piece[1024];
      bool lost = false;
      size_t got;
      while ((got = consoleRing.read(from, piece, sizeof(piece), lost)) > 0) {
        answer.add(piece, got, millis());
        from += got;
      }
      complete = answer.complete(millis());
    }
    length = answer.length();
    // The journal was already being sent, to the USB port: this is the end of that one, the next one is whole
    if (complete && strcmp(line, "j") == 0 && !answer.hasLine("JOURNAL")) {
      complete = false;
      continue;
    }
    break;
  }
  if (length == 0) {
    web.send(504, "text/plain", "No answer from the machine.\n");
    return;
  }
  web.send_P(complete ? 200 : 206, "text/plain", answerText);   // a cut answer is still shown, and says so
}

// The line of the request, checked; "" once it has been refused
static String lineOfRequest(int &kind) {
  const String line = web.arg("c");
  kind = line.length() < 40 ? commandKind(line.c_str()) : 0;
  if (kind == 0) {
    web.send(400, "text/plain", "Not a console line: one printable line of 1 to 39 characters.\n");
    return String();
  }
  return line;
}

static void handleCommand() {
  if (!actionAllowed()) {
    return;
  }
  int kind;
  const String line = lineOfRequest(kind);
  if (kind != 0 && (!lateLineMayStart(line.c_str()) || stillWanted())) {
    exchange(line.c_str(), kind);
  }
}

static void handleJournal() {
  exchange("j", 1);
}

// What the machine says is read from /console: a test may last minutes
static void handleSend() {
  if (!actionAllowed()) {
    return;
  }
  int kind;
  const String line = lineOfRequest(kind);
  if (kind != 0 && (!lateLineMayStart(line.c_str()) || stillWanted())) {
    const bool sent = sendLine(line.c_str());
    web.send(sent ? 200 : 503, "text/plain", sent ? "sent\n" : "The machine does not take the line.\n");
  }
}

// /console?since=N: what the console said after the position N (the X-Next of the previous answer; without it only the position)
static void handleConsole() {
  uint32_t next = consoleRing.total();
  bool lost = false;
  String text;
  if (consoleRing.ready() && web.hasArg("since")) {
    uint32_t from = (uint32_t)strtoul(web.arg("since").c_str(), nullptr, 10);
    if (from > next) {
      from = next;   // a position from before a restart: from now on
    }
    if (next - from > CONSOLE_SHOWN_BYTES) {
      from = next - CONSOLE_SHOWN_BYTES;
      lost = true;
    }
    text.reserve(next - from);
    char piece[512];
    while (from < next) {
      const size_t got = consoleRing.read(from, piece, min((size_t)(next - from), sizeof(piece)), lost);
      text.concat(piece, got);
      from += got;
    }
    next = from;
  }
  web.sendHeader("X-Next", String((unsigned long)next));
  web.sendHeader("X-Lost", lost ? "1" : "0");
  web.sendHeader("Cache-Control", "no-store");
  web.send(200, "text/plain; charset=utf-8", text);
}

// ---------------------------------------------------------------- The files

static void restForFiles() { delay(1); }

// The turn is given back between the pieces, before the network is waited for
static size_t readPiece(File &file, uint8_t *piece, size_t size) {
  const FileTurn turn(restForFiles);
  return file.read(piece, size);
}

static void sendFile(File &file, size_t size, const char *type) {
  web.setContentLength(size);
  web.send(200, type, "");
  WiFiClient client = web.client();
  uint8_t piece[1024];
  size_t length;
  const uint32_t from = millis();
  while (millis() - from < SEND_MAX_MS && (length = readPiece(file, piece, sizeof(piece))) > 0 && client.write(piece, length) == length) {
    webWatch.alive(millis());
  }
}

static uint8_t *curveBytes = nullptr;   // in the PSRAM

// /curve?n=6: the file of the curve of that coffee, as it is (storage/CurveFile.h). It is read whole and checked before anything is sent: the loop may
// replace it meanwhile
static void handleCurve() {
  const String number = web.arg("n");
  const long n = number.toInt();
  size_t size = 0;
  if (curveBytes != nullptr && number.length() > 0 && n >= 0 && n <= 255) {
    const FileTurn turn(restForFiles);
    size = readCurveOfLine((uint8_t)n, curveBytes);
  }
  web.sendHeader("Cache-Control", "no-store");
  if (size == 0) {
    web.send(404, "text/plain", "No curve of that coffee.\n");
    return;
  }
  web.send_P(200, "application/octet-stream", reinterpret_cast<PGM_P>(curveBytes), size);
}

// ---------------------------------------------------------------- The updates (UpdatesXiao)

static const char *const UPDATE_USER = "admin";

// As on the bridge: HTTP Digest, the password itself never travels; Basic, which sends it as it is, is refused even when right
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

// Before any web.upload(): the core calls the upload handlers for every other body too, and web.upload() is then a null reference
static bool isMultipart() {
  return web.header("Content-Type").startsWith("multipart/");
}

static void takePiece(GuardedUpload &into) {
  if (!isMultipart()) {
    return;   // answered by finishUpload()
  }
  webWatch.alive(millis());
  HTTPUpload &upload = web.upload();
  if (!passwordProven()) {
    return;
  }
  wifiHold();
  if (upload.status == UPLOAD_FILE_START) {
    into.start();
  } else if (upload.status == UPLOAD_FILE_WRITE) {
    into.piece(upload.buf, upload.currentSize);
  } else if (upload.status == UPLOAD_FILE_END) {
    into.end();
  } else if (upload.status == UPLOAD_FILE_ABORTED) {
    web.spendNonce();   // the handler that spends it is not called for a cut upload
    into.cut();
  }
}

// true: the file is kept, and the answer is still to be sent. Otherwise answers itself
static bool finishUpload(GuardedUpload &of, const char *what) {
  if (!updateAllowed()) {
    return false;
  }
  if (!isMultipart()) {
    web.send(415, "text/plain", "Refused, nothing was written: send the file as a multipart form (curl -F name=@file).\n");
    return false;
  }
  const GuardedUpload::Outcome outcome = of.finish();
  if (outcome == GuardedUpload::KEPT) {
    return true;
  }
  logEvent("%s refused: %s", what, of.why());
  web.send(outcome == GuardedUpload::IN_USE ? 409 : 400, "text/plain", String("Refused: ") + of.why() + ".\n");
  return false;
}

static void handleUpdateUpload() {
  takePiece(firmwareUpload);
}

static void handleUpdate() {
  if (!finishUpload(firmwareUpload, "Firmware")) {
    return;
  }
  logEvent("Firmware %s received: restart asked, at rest", uploadedVersion());
  char text[160];
  snprintf(text, sizeof(text), "STARTED: %s is received (%u bytes), the machine restarts with it once nobody has used it for some seconds.\n",
           uploadedVersion(), (unsigned)firmwareUpload.length());
  web.send(202, "text/plain", text);
  web.client().flush();
  restartWanted.store(true);
}

// The route of the bridge, where an update can wait for the R4. Here it is taken as soon as it is received
static void handleUpdateCancel() {
  if (updateAllowed()) {
    web.send(firmwareWaits() ? 409 : 404, "text/plain", firmwareWaits() ? "The new firmware is received: too late to cancel.\n" : "No pending update.\n");
  }
}

static void handleAppUpload() {
  takePiece(appUpload);
}

static void handleApp() {
  if (finishUpload(appUpload, "App")) {
    logEvent("App: a new APK is kept (%.8s)", appMd5());
    web.send(200, "text/plain", String("OK ") + appMd5() + "\n");
  }
}

static void handleAppDownload() {
  File file;
  size_t size = 0;
  if (appMd5()[0]) {
    const FileTurn turn(restForFiles);
    file = LittleFS.open(APP_FILE, "r");
    size = file ? file.size() : 0;
  }
  if (!file) {
    web.send(404, "text/plain", "No app kept by the machine.\n");
    return;
  }
  sendFile(file, size, "application/vnd.android.package-archive");
  const FileTurn turn(restForFiles);
  file.close();
}

// ---------------------------------------------------------------- The profiles (ProfilesXiao)

static void handleProfiles() {
  if (web.method() == HTTP_GET) {
    profilesAnswer(web);
  } else if (actionAllowed()) {
    profilesWrite(web);
  }
}

static void handleProfileRemove() {
  if (actionAllowed()) {
    profilesRemove(web);
  }
}

static void handlePage() {
  web.sendHeader("Content-Encoding", "gzip");
  web.sendHeader("Cache-Control", "no-cache");
  web.send_P(200, "text/html; charset=utf-8", reinterpret_cast<PGM_P>(PAGE_GZ), sizeof(PAGE_GZ));
}

// ---------------------------------------------------------------- The scale, the state

// 303: the tare is ASKED (the task of the scale sends it); 503: the scale is not there
static void handleTare() {
  if (!actionAllowed()) {
    return;
  }
  if (!stillWanted()) {   // (a tare in the middle of the next coffee would falsify its weight)
    return;
  }
  const bool there = scaleState().connected;
  if (there) {
    scaleTare();
  }
  web.sendHeader("Location", "/status");
  web.send(there ? 303 : 503, "text/plain", there ? "" : "The scale is not connected.\n");
}

// What the phone app and the page poll: every key of the bridge, so that both work with either. r4 is "the machine is there": it is this board.
// bridgeVersion and r4Version are the same firmware. machineOff is new.
static void handleState() {
  const ScaleState scale = scaleState();
  char grams[16] = "null";
  if (scale.weighs) {
    snprintf(grams, sizeof(grams), "%.1f", scale.grams);
  }
  char json[640];
  snprintf(json, sizeof(json),
           "{\"r4\":true,\"bootloader\":false,\"scale\":\"%s\",\"grams\":%s,\"battery\":%d,\"weightsSent\":%lu,\"weightsFailed\":0,"
           "\"rssi\":%d,\"usb\":\"none, the machine is this board\",\"updating\":%s,\"update\":\"%s\",\"updatePercent\":-1,"
           "\"bridgeVersion\":\"" FIRMWARE_VERSION "\",\"r4Version\":\"" FIRMWARE_VERSION "\",\"pending\":null,\"pendingMinutes\":-1,\"pendingTries\":0,"
           "\"appMd5\":\"%s\",\"machineOff\":%s}",
           scale.name, grams, scale.connected ? scale.battery : -1, (unsigned long)scale.taken, (int)WiFi.RSSI(), firmwareWaits() ? "true" : "false",
           firmwareWaits() ? "received, waits for the restart" : "none since the start", appMd5(), machineWord.machineOff() ? "true" : "false");
  web.sendHeader("Cache-Control", "no-store");
  web.send(200, "application/json", json);
}

// Free in the file system, as last counted: it takes a walk through all of it, which is for a machine at rest
static const char *freeInFiles() {
  static char text[24] = "not counted yet";
  if (flashGate.open()) {
    const FileTurn turn(restForFiles);
    if (flashGate.open()) {
      snprintf(text, sizeof(text), "%lu KB", (unsigned long)((LittleFS.totalBytes() - LittleFS.usedBytes()) / 1024));
    }
  }
  return text;
}

static void handleStatus() {
  const ScaleState scale = scaleState();
  char text[160];
  String page = F("<!DOCTYPE html><meta name=viewport content='width=device-width'><title>Coffee machine</title>"
                  "<h2>Coffee machine</h2><p><a href=/>The journal and its curves</a></p>"
                  "<section><p>Firmware " FIRMWARE_VERSION);
  page += machineWord.machineOff() ? F("<br>The machine is switched off") : F("");
  page += F("</p></section><section><h2>Scale and Wi-Fi</h2><p>Scale: ");
  if (scale.connected) {
    snprintf(text, sizeof(text), "connected, <b>%.1f g</b>, battery %d %%", scale.grams, scale.battery);
  } else {
    snprintf(text, sizeof(text), "%s (switch it on, and close the scale in the phone app)", scale.name);
  }
  page += text;
  page += F("</p><p><button onclick=\"fetch('/tare',{method:'POST',headers:{'X-Coffee':'1'},redirect:'manual'}).then(function(){location.reload();})\">Tare</button></p>");
  snprintf(text, sizeof(text), "<p>Wi-Fi %d dBm<br>Free memory %lu B, PSRAM %lu KB<br>Free in the file system: %s</p>", (int)WiFi.RSSI(),
           (unsigned long)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned long)(ESP.getFreePsram() / 1024), freeInFiles());
  page += text;
  page += F("<p><a href=/journal>The journal as text</a> | <a href=/log>The event log</a> | <a href=/memory>The memory</a></p></section>"
            "<section><h2>Update of the machine</h2><form method=post action=/update enctype=multipart/form-data><input type=file name=firmware accept=.bin> "
            "<button>Update</button></form><p>At rest only: a coffee started meanwhile drops it. User admin, the password of the updates.</p></section>"
            "<section><h2>Console of the machine</h2>" CONSOLE_FIELD CONSOLE_COMMANDS);
  web.send(200, "text/html", page);
}

static void handleLog() {
  String text;
  text.reserve(10000);
  addLogText(text);
  web.sendHeader("Cache-Control", "no-store");
  web.send(200, "text/plain; charset=utf-8", text);
}

// ---------------------------------------------------------------- The memory of the last 24 h, to find a leak, as on the bridge

struct MemorySample {
  uint32_t seconds;
  uint32_t freeHeap;
  uint32_t largestBlock;
  uint32_t freePsram;
  const char *scale;
};
static const uint32_t MEMORY_PERIOD_MS = 5UL * 60UL * 1000UL;
static const size_t MEMORY_SAMPLES = 288;
static MemorySample *memorySamples = nullptr;   // in the PSRAM
static size_t memoryCount = 0;                  // since the start; the last MEMORY_SAMPLES are kept

static void sampleMemory() {
  static uint32_t lastMs = 0;
  if (memorySamples == nullptr || (memoryCount > 0 && millis() - lastMs < MEMORY_PERIOD_MS)) {
    return;
  }
  lastMs = millis();
  memorySamples[memoryCount++ % MEMORY_SAMPLES] = {(uint32_t)(millis() / 1000), (uint32_t)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                                                   (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL), ESP.getFreePsram(), scaleState().name};
}

static void handleMemory() {
  String text;
  text.reserve(20000);
  char line[128];
  snprintf(line, sizeof(line), "Uptime %lu s, free now %lu B, lowest since the start %lu B, stack left: web %lu B, scale %lu B\nuptime_s free_B largest_B psram_KB scale\n",
           (unsigned long)(millis() / 1000), (unsigned long)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
           (unsigned long)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL), (unsigned long)uxTaskGetStackHighWaterMark(nullptr),
           (unsigned long)scaleStackLeft());
  text += line;
  for (size_t i = memoryCount > MEMORY_SAMPLES ? memoryCount - MEMORY_SAMPLES : 0; i < memoryCount; i++) {
    const MemorySample &sample = memorySamples[i % MEMORY_SAMPLES];
    snprintf(line, sizeof(line), "%lu %lu %lu %lu %s\n", (unsigned long)sample.seconds, (unsigned long)sample.freeHeap,
             (unsigned long)sample.largestBlock, (unsigned long)(sample.freePsram / 1024UL), sample.scale);
    text += line;
  }
  web.sendHeader("Cache-Control", "no-store");
  web.send(200, "text/plain; charset=utf-8", text);
}

// ---------------------------------------------------------------- The tasks

static void webTask(void *) {
  while (!flashGate.open()) {
    delay(100);   // the first start of the radio keeps its calibration in the flash
  }
  wifiBegin();
  scaleBegin();
  updatesBegin();

  web.on("/", handlePage);
  web.on("/status", handleStatus);
  web.on("/journal", handleJournal);
  web.on("/command", handleCommand);
  web.on("/send", handleSend);
  web.on("/console", handleConsole);
  web.on("/curve", HTTP_GET, handleCurve);
  web.on("/state", handleState);
  web.on("/log", handleLog);
  web.on("/memory", handleMemory);
  web.on("/profiles", handleProfiles);
  web.on("/profiles/remove", handleProfileRemove);
  web.on("/tare", handleTare);
  web.on("/update", HTTP_POST, handleUpdate, handleUpdateUpload);
  web.on("/update/cancel", HTTP_POST, handleUpdateCancel);
  web.on("/app", HTTP_POST, handleApp, handleAppUpload);
  web.on("/app.apk", HTTP_GET, handleAppDownload);
  static const char *headers[] = {"Content-Type", ACTION_HEADER, "Host"};   // the core keeps only the headers asked for
  web.collectHeaders(headers, 3);
  web.begin();

  bool probeSilent = false;   // as last written in the log
  for (;;) {
    webWatch.alive(millis());
    wifiUpdate();
    if (machineWord.probeSilent() != probeSilent) {
      probeSilent = !probeSilent;
      logEvent(probeSilent ? "Probe: not read for 1 s, the heater is off" : "Probe: read again, the heater may go on");
    }
    updatesUpdate();
    sampleMemory();
    if (web.idle()) {
      held.idle(millis());
    }
    web.handleClient();
    delay(2);
  }
}

// An upload whose sender goes silent holds the server for ever (the core waits for its next byte). The machine does not notice; only a restart gives the
// network back, and only the control says when.
static void watchTask(void *) {
  for (;;) {
    delay(1000);
    if (webWatch.frozen(millis()) && !restartWanted.exchange(true)) {
      logEvent("Web server frozen for 60 s (an upload cut?): restart asked, at rest");
    }
  }
}

void webBegin() {
  answerText = static_cast<char *>(ps_malloc(ANSWER_BYTES));
  curveBytes = static_cast<uint8_t *>(ps_malloc(CURVE_FILE_MAX));
  memorySamples = static_cast<MemorySample *>(ps_malloc(MEMORY_SAMPLES * sizeof(MemorySample)));

  // The watchdog of the machine watches the idle task of this core too, by default: a server that spins would restart the board in the middle of a coffee.
  // The main loop and the task of the I2C bus are watched as before.
  disableCore0WDT();
  webWatch.alive(millis());
  if (xTaskCreatePinnedToCore(webTask, "web", WEB_STACK_BYTES, nullptr, WEB_PRIORITY, nullptr, LINK_CORE) != pdPASS) {
    logEvent("Memory: no web server");
    scaleBegin();   // the scale does not need it
    return;
  }
  xTaskCreatePinnedToCore(watchTask, "webwatch", 3072, nullptr, WATCH_PRIORITY, nullptr, LINK_CORE);
}
