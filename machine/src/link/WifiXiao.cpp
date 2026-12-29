// WifiXiao.cpp: see WifiXiao.h

#include "WifiXiao.h"
#include <ESPmDNS.h>
#include <Preferences.h>
#include <WiFi.h>
#include "FlashGate.h"
#include "LogXiao.h"
#include "../../../bridge/src/bridge/RoamRepeats.h"
#include "Secrets.h"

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

// WIFI_SSID / WIFI_PASSWORD, plus WIFI_SSID_2 / WIFI_PASSWORD_2 if wifi_secrets.h defines them (WIFI_PASSWORD if no WIFI_PASSWORD_2). No order of preference: at start-up,
// and after 10 s without a connection, the board scans and joins the known access point it hears best. While connected, every 5 min,
// and only if the signal is bad (below ROAM_BELOW_DBM), it scans again and moves to a known access point heard ROAM_MARGIN_DB better;
// never while something is uploaded or a coffee runs. A good signal is never left (moving cuts the connections). On a short loss the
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

static bool preferredChanged = false;   // to be written, at rest

static void keepPreferredAp(const uint8_t *bssid) {
  if (bssid == nullptr || memcmp(bssid, preferredBssid, sizeof(preferredBssid)) == 0) {
    return;   // written only when it changes
  }
  memcpy(preferredBssid, bssid, sizeof(preferredBssid));
  preferredChanged = true;
}

static void savePreferredAp() {
  if (!preferredChanged || !flashGate.open()) {
    return;
  }
  preferredChanged = false;
  Preferences store;
  if (store.begin("wifi", false)) {
    store.putBytes("bssid", preferredBssid, sizeof(preferredBssid));
    store.end();
  }
}

static uint32_t heldAtMs = 0;   // 0: never

void wifiHold() {
  heldAtMs = millis() | 1;
}

// Not a good time to move
static bool wifiBusy() {
  return !flashGate.open() || (heldAtMs != 0 && millis() - heldAtMs < 60000);
}

// The scans that find nothing better, counted and not written each time (RoamRepeats.h)
static RoamRepeats roamRepeats;
static volatile bool wifiDropped = false;   // set by the Wi-Fi task: a loss, also one wifiUpdate() has not seen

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

void wifiUpdate() {
  enum Scan { NONE, TO_JOIN, TO_ROAM };
  static Scan scan = NONE;
  static uint32_t lostSinceMs = 0;     // 0: connected
  static uint32_t lastTryMs = 0;       // 0: nothing tried yet (start-up)
  static uint32_t lastRoamCheckMs = 0; // 0: not connected yet (the first check is 5 min after the connection)
  static bool preferredTried = false;  // the preferred one was asked and has not connected yet: the next try takes the best
  static int roamRssi = 0;             // the bad signal that started the scan to roam
  const uint32_t now = millis();
  // The core joins again by itself after a loss, whatever goes on, and scans when it does not find the access point: not during a coffee. Nothing tells it to
  // start again afterwards, so a network lost meanwhile is joined below, 10 s after its loss at the earliest.
  WiFi.setAutoReconnect(flashGate.open());
  savePreferredAp();
  if (wifiDropped) {
    wifiDropped = false;
    endRoamRepeats();
  }
  if (scan == NONE) {
    if (WiFi.status() == WL_CONNECTED) {
      lostSinceMs = 0;
      preferredTried = false;
      if (lastRoamCheckMs == 0) {
        keepPreferredAp(WiFi.BSSID());   // the one connected to, at each new connection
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
    if (!due || !flashGate.open()) {
      return;   // (not during a coffee: a scan takes the radio from the scale, and the coffee does not need the network)
    }
    lastTryMs = now | 1;
    WiFi.disconnect();
    if (WiFi.scanNetworks(true) == WIFI_SCAN_FAILED) {   // asynchronous: the web server goes on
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

void wifiBegin() {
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
  WiFi.persistent(false);   // the networks are in the program: the Wi-Fi keeps nothing in the flash
  WiFi.setHostname(LINK_HOST_NAME);
  loadPreferredAp();
  WiFi.mode(WIFI_STA);
  // joined by wifiUpdate(): the known network heard best; the core then reconnects by itself after a short loss

  // UTC, to date the curves (WallClock.h). It only starts the questions: the answers come by themselves, now or once there is a network
  configTime(0, 0, "pool.ntp.org", "time.google.com");

  if (!MDNS.begin(LINK_HOST_NAME) || !MDNS.addService("http", "tcp", 80)) {
    logEvent("Wi-Fi: the name " LINK_HOST_NAME ".local is not announced");
  }
}
