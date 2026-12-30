// TimemoreDot.cpp: see TimemoreDot.h

#include "TimemoreDot.h"
#include <stdarg.h>

using namespace timemore_dot;

namespace {

const NimBLEUUID SERVICE_UUID((uint16_t)0xFFF0);
const NimBLEUUID WEIGHT_UUID((uint16_t)0xFFF1);    // notifications of the scale
const NimBLEUUID COMMAND_UUID((uint16_t)0xFFF2);   // commands to the scale

const int CONNECT_ATTEMPTS = 3;
const uint32_t CONNECT_RETRY_DELAY_MS = 500;       // the scale can keep its end of an old link open for a moment
const uint8_t CONNECT_TIMEOUT_S = 8;
const uint32_t SETTLE_AFTER_SUBSCRIBE_MS = 500;
const uint32_t SETTLE_BETWEEN_COMMANDS_MS = 200;
const uint32_t RETRY_WAIT_MS = 1000;
const uint32_t SCAN_WINDOW_S = 60;   // see startScan(): a scan of the scale ends after this, and a new one starts at once

// Does the name contain "dot" (any case)? With the service FFF0 that is how the Dot is recognised when its name differs.
bool containsDot(const std::string &name) {
  for (size_t i = 0; i + 3 <= name.size(); i++) {
    if ((name[i] == 'd' || name[i] == 'D') && (name[i + 1] == 'o' || name[i + 1] == 'O') && (name[i + 2] == 't' || name[i + 2] == 'T')) {
      return true;
    }
  }
  return false;
}

}  // namespace

//-----------------------------------------------------------------------------------/
//---------------------------     BLUETOOTH CALLBACKS    ----------------------------/
//-----------------------------------------------------------------------------------/

// Bluetooth task: only decides whether this advertisement is the scale; the work is done by update().
void TimemoreDot::ScanCallbacks::onResult(NimBLEAdvertisedDevice *device) {
  owner_.advertisements_++;
  if (owner_.scanLog_) {
    const std::string address = device->getAddress().toString();
    bool known = false;
    for (uint8_t i = 0; i < owner_.seenCount_; i++) {
      known = known || (owner_.seen_[i] == address);
    }
    if (!known && owner_.seenCount_ < 24) {
      owner_.seen_[owner_.seenCount_++] = address;
      owner_.log("Seen %s \"%s\" rssi %d%s", address.c_str(), device->getName().c_str(), device->getRSSI(),
                 device->isAdvertisingService(SERVICE_UUID) ? " service FFF0" : "");
    }
  }
  if (owner_.found_) {
    return;
  }
  bool match;
  if (!owner_.forcedAddress_.empty()) {
    match = (device->getAddress() == NimBLEAddress(owner_.forcedAddress_));
  } else {
    const std::string name = device->getName();
    match = isDotName(name.c_str()) || (device->isAdvertisingService(SERVICE_UUID) && containsDot(name));
  }
  if (match) {
    owner_.target_ = device->getAddress();
    owner_.found_ = true;
  }
}

void TimemoreDot::ClientCallbacks::onDisconnect(NimBLEClient *) {
  owner_.disconnected_ = true;
}

//-----------------------------------------------------------------------------------/
//---------------------------        PUBLIC       -----------------------------------/
//-----------------------------------------------------------------------------------/
TimemoreDot::TimemoreDot() : scanCallbacks_(*this), clientCallbacks_(*this), target_("00:00:00:00:00:00") {}

TimemoreDot::~TimemoreDot() {
  end();
}

const char *TimemoreDot::stateName(State state) {
  switch (state) {
    case STATE_IDLE:       return "idle";
    case STATE_SCANNING:   return "scanning";
    case STATE_CONNECTING: return "connecting";
    case STATE_CONNECTED:  return "connected";
    case STATE_RETRY_WAIT: return "waiting to retry";
  }
  return "?";
}

void TimemoreDot::begin(const char *address) {
  forcedAddress_ = (address != nullptr) ? address : "";
  if (!NimBLEDevice::getInitialized()) {
    NimBLEDevice::init("");
  }
  // The Dot streams only on an encrypted link: bonding, no man-in-the-middle protection (no keyboard or screen), secure connections
  NimBLEDevice::setSecurityAuth(true, false, true);
  startScan();
}

void TimemoreDot::end() {
  if (state_ == STATE_IDLE) {
    return;
  }
  if (NimBLEDevice::getInitialized()) {
    NimBLEDevice::getScan()->stop();
  }
  cleanupClient();
  found_ = false;
  setState(STATE_IDLE);
}

void TimemoreDot::forgetBonds() {
  if (NimBLEDevice::getInitialized()) {
    NimBLEDevice::deleteAllBonds();
    log("Pairing keys erased");
  }
}

void TimemoreDot::update() {
  switch (state_) {
    case STATE_IDLE:
      break;

    case STATE_SCANNING:
      if (found_) {
        NimBLEDevice::getScan()->stop();
        log("Scale found: %s", target_.toString().c_str());
        setState(STATE_CONNECTING);
      } else if (!NimBLEDevice::getScan()->isScanning()) {
        startScan();   // the window is over (see startScan()): a new one, its leftovers freed
      }
      break;

    case STATE_CONNECTING:
      if (connectToScale()) {
        setState(STATE_CONNECTED);
      } else {
        cleanupClient();
        setState(STATE_RETRY_WAIT);
      }
      break;

    case STATE_CONNECTED:
      if (disconnected_ || client_ == nullptr || !client_->isConnected()) {
        log("Link lost");
        cleanupClient();
        setState(STATE_RETRY_WAIT);
      } else if (muteGuard_.shouldLeave(millis())) {
        log("Nothing from the scale for %lu s: disconnecting", (unsigned long)(MuteGuard::MUTE_MS / 1000));
        client_->disconnect();   // the end of the link is seen above; asked again if it does not come
      } else if (unitGuard_.shouldSendGram(millis())) {
        log("The scale is not in grams: asking for grams");
        sendGram();
      }
      break;

    case STATE_RETRY_WAIT:
      if (millis() - stateSince_ >= RETRY_WAIT_MS) {
        startScan();
      }
      break;
  }
}

TimemoreDot::Reading TimemoreDot::reading() const {
  portENTER_CRITICAL(&lock_);
  const Reading copy = reading_;
  portEXIT_CRITICAL(&lock_);
  return copy;
}

bool TimemoreDot::takeReading(Reading &reading) {
  portENTER_CRITICAL(&lock_);
  const bool isNew = (reading_.sequence != takenSequence_);
  if (isNew) {
    reading = reading_;
    takenSequence_ = reading_.sequence;
  }
  portEXIT_CRITICAL(&lock_);
  return isNew;
}

bool TimemoreDot::tare() {
  return sendCommand(CMD_TARE);
}

bool TimemoreDot::startTimer() {
  const uint8_t action = TIMER_START;
  return sendCommand(CMD_TIMER, &action, 1);
}

bool TimemoreDot::stopTimer() {
  const uint8_t action = TIMER_STOP;
  return sendCommand(CMD_TIMER, &action, 1);
}

bool TimemoreDot::resetTimer() {
  const uint8_t action = TIMER_RESET;
  return sendCommand(CMD_TIMER, &action, 1);
}

bool TimemoreDot::requestBattery() {
  return sendCommand(QUERY_BATTERY, nullptr, 0, CLASS_QUERY);
}

bool TimemoreDot::powerOff() {
  return sendCommand(CMD_POWER_OFF);
}

//-----------------------------------------------------------------------------------/
//---------------------------       PRIVATE       -----------------------------------/
//-----------------------------------------------------------------------------------/
void TimemoreDot::setState(State state) {
  if (state != state_) {
    state_ = state;
    stateSince_ = millis();
    log("State: %s", stateName(state));
  }
}

void TimemoreDot::startScan() {
  found_ = false;
  NimBLEScan *scan = NimBLEDevice::getScan();
  scan->setAdvertisedDeviceCallbacks(&scanCallbacks_, false);
  scan->setActiveScan(true);   // the name can be in the scan response
  scan->setInterval(100);
  scan->setWindow(99);
  // By default NimBLE keeps every device it hears in its results until clearResults(): with a scan that never ends, each phone,
  // watch or beacon around (and they change their address every few minutes) adds a few hundred bytes, for ever (about 70 KB in
  // 7 h measured on the bridge, given back only at the next scan). 0: each device is freed once its callback is done; the devices
  // that never send their scan response stay until the end of the scan, so the scan is also cut into windows (update() restarts it).
  scan->setMaxResults(0);
  scan->clearResults();
  scan->start(SCAN_WINDOW_S, nullptr, false);
  setState(STATE_SCANNING);
}

void TimemoreDot::cleanupClient() {
  weightCharacteristic_ = nullptr;
  commandCharacteristic_ = nullptr;
  if (client_ != nullptr) {
    NimBLEDevice::deleteClient(client_);
    client_ = nullptr;
  }
  found_ = false;
}

// After a previous session the Dot can keep its end of the old link open for a moment: the first attempt may fail.
bool TimemoreDot::openLink() {
  for (int attempt = 1; attempt <= CONNECT_ATTEMPTS; attempt++) {
    disconnected_ = false;
    client_ = NimBLEDevice::createClient();
    client_->setClientCallbacks(&clientCallbacks_, false);
    client_->setConnectTimeout(CONNECT_TIMEOUT_S);
    if (client_->connect(target_)) {
      return true;
    }
    log("Connect attempt %d of %d failed", attempt, CONNECT_ATTEMPTS);
    NimBLEDevice::deleteClient(client_);
    client_ = nullptr;
    if (attempt < CONNECT_ATTEMPTS) {
      delay(CONNECT_RETRY_DELAY_MS);
    }
  }
  return false;
}

bool TimemoreDot::connectToScale() {
  log("Connecting to %s", target_.toString().c_str());
  if (!openLink()) {
    return false;
  }
  if (!client_->secureConnection()) {
    log("Securing the link failed (if it keeps failing, call forgetBonds())");
    return false;
  }
  if (!discoverAndSubscribe()) {
    return false;
  }
  configureScale();
  portENTER_CRITICAL(&lock_);
  reading_ = Reading();   // a new session: sequence 0 until the first sample
  takenSequence_ = 0;
  portEXIT_CRITICAL(&lock_);
  muteGuard_.heard(millis());
  return true;
}

bool TimemoreDot::discoverAndSubscribe() {
  NimBLERemoteService *service = client_->getService(SERVICE_UUID);
  if (service == nullptr) {
    log("Service FFF0 not found: this is not a Dot");
    return false;
  }
  weightCharacteristic_ = service->getCharacteristic(WEIGHT_UUID);
  commandCharacteristic_ = service->getCharacteristic(COMMAND_UUID);
  if (weightCharacteristic_ == nullptr || commandCharacteristic_ == nullptr) {
    log("Characteristics FFF1 / FFF2 not found");
    return false;
  }
  parser_.reset();
  unitGuard_.reset();
  battery_ = -1;
  auto callback = [this](NimBLERemoteCharacteristic *, uint8_t *data, size_t length, bool) { onNotify(data, length); };
  // Some stacks mis-report the property bits: try notifications first, then indications, instead of checking them
  if (weightCharacteristic_->subscribe(true, callback) || weightCharacteristic_->subscribe(false, callback)) {
    return true;
  }
  log("Subscribing to FFF1 failed");
  return false;
}

// Puts the scale in a known state: grams, standard weighing mode (no tare: the user's tare is kept), then asks for the battery once.
void TimemoreDot::configureScale() {
  delay(SETTLE_AFTER_SUBSCRIBE_MS);
  sendGram();
  delay(SETTLE_BETWEEN_COMMANDS_MS);
  const uint8_t standardMode[] = {0x01, 0x00};
  sendCommand(CMD_MODE, standardMode, sizeof(standardMode));
  delay(SETTLE_BETWEEN_COMMANDS_MS);
  requestBattery();
}

bool TimemoreDot::sendGram() {
  const uint8_t unit = UNIT_GRAM;
  return sendCommand(CMD_UNIT, &unit, 1);
}

// Bluetooth task
void TimemoreDot::onNotify(const uint8_t *data, size_t length) {
  muteGuard_.heard(millis());
  parser_.feed(data, length);
  Frame frame;
  while (parser_.next(frame)) {
    WeightReport weight;
    uint8_t percent;
    unitGuard_.onFrame(frame);
    if (decodeWeight(frame, weight)) {
      if (unitGuard_.wrongUnit()) {
        continue;   // not grams: the sample is dropped, update() asks for grams
      }
      if (weight.overloaded()) {
        continue;   // beyond a limit of the scale: not a weight (the phone app drops it too)
      }
      Reading copy;
      portENTER_CRITICAL(&lock_);
      reading_.grams = weight.grams;
      reading_.gramsPerSecond = weight.gramsPerSecond;
      reading_.timerSeconds = weight.timerSeconds;
      reading_.flags = weight.flags;
      reading_.timestampMs = millis();
      reading_.sequence++;
      copy = reading_;
      portEXIT_CRITICAL(&lock_);
      if (callback_ != nullptr) {
        callback_(copy, callbackContext_);
      }
    } else if (decodeBattery(frame, percent)) {
      battery_ = percent;
    }
  }
}

bool TimemoreDot::sendCommand(uint8_t type, const uint8_t *payload, size_t length, uint8_t frameClass) {
  if (!isConnected() && state_ != STATE_CONNECTING) {
    return false;
  }
  if (client_ == nullptr || !client_->isConnected() || commandCharacteristic_ == nullptr) {
    return false;
  }
  uint8_t frame[MAX_FRAME_LENGTH];
  const size_t size = buildFrame(frameClass, type, payload, length, frame, sizeof(frame));
  if (size == 0) {
    return false;
  }
  // Without a response: the Dot answers through the notifications, not through the write
  if (!commandCharacteristic_->writeValue(frame, size, false)) {
    log("Writing command 0x%02X failed", type);
    return false;
  }
  return true;
}

void TimemoreDot::log(const char *format, ...) const {
  if (log_ == nullptr) {
    return;
  }
  char text[96];
  va_list args;
  va_start(args, format);
  vsnprintf(text, sizeof(text), format, args);
  va_end(args);
  log_->print(F("[TimemoreDot] "));
  log_->println(text);
}
