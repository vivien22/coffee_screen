// ScaleXiao.cpp: see ScaleXiao.h

#include "ScaleXiao.h"
#include <Arduino.h>
#include <NimBLEDevice.h>
#include <TimemoreDot.h>
#include "FlashGate.h"
#include "LogXiao.h"
#include "ScaleFeed.h"

static const uint32_t TASK_STACK_BYTES = 8192;    // as on the bridge
static const UBaseType_t TASK_PRIORITY = 3;       // the same: above the web server, so that a tare does not wait for a page
static const BaseType_t TASK_CORE = 0;            // the core of the radio; the main loop has the other one
static const uint32_t PASS_MS = 10;

static TimemoreDot dot;
static ScaleFeed feed;            // the main loop only
static TareRequest tareRequest;   // the main loop asks, the task sends
static TaskHandle_t task = nullptr;
static std::atomic<uint32_t> taken{0};

// Everything but a pairing, which writes in the flash (see ScaleXiao.h). An unknown scale found in the middle of a coffee is connected at rest
static bool mayRun() {
  const bool connecting = dot.state() == TimemoreDot::STATE_CONNECTING;
  return mayRunScale(dot.isConnected(), flashGate.open(), !connecting, NimBLEDevice::getNumBonds() > 0,
                     connecting && NimBLEDevice::isBonded(NimBLEAddress(dot.deviceAddress())));
}

// The pairing is made in the task of the Bluetooth, on its own when the scale has lost the key kept here (the key is deleted, then made again), or while a coffee
// starts. So the gate is looked at under it too: with the gate closed nothing is deleted, the connection fails and is tried again; nor kept, and
// the scale is paired again at rest.
static ble_store_write_fn *writeKey = nullptr;
static ble_store_delete_fn *deleteKey = nullptr;

static int writeKeyAtRest(int type, const union ble_store_value *value) {
  return flashGate.open() ? writeKey(type, value) : BLE_HS_ESTORE_FAIL;
}

static int deleteKeyAtRest(int type, const union ble_store_key *key) {
  return flashGate.open() ? deleteKey(type, key) : BLE_HS_ESTORE_FAIL;
}

static void guardKeys() {
  writeKey = ble_hs_cfg.store_write_cb;
  deleteKey = ble_hs_cfg.store_delete_cb;
  if (writeKey != nullptr && deleteKey != nullptr) {
    ble_hs_cfg.store_write_cb = writeKeyAtRest;
    ble_hs_cfg.store_delete_cb = deleteKeyAtRest;
  }
}

static void runTask(void *) {
  while (!flashGate.open()) {
    vTaskDelay(pdMS_TO_TICKS(100));   // the first start of the radio keeps its calibration in NVS
  }
  dot.setLog(&scaleLogPrint());
  dot.begin();   // never a tare on connection: the control takes the weight at the start of the extraction as its zero
  guardKeys();   // (before any connection: update() makes them)
  for (;;) {
    if (mayRun()) {
      dot.update();
    }
    if (tareRequest.take(dot.isConnected(), millis())) {
      dot.tare();   // the tared weights follow; the pump does not wait for them (ScaleVolume)
    }
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(PASS_MS));   // a tare wakes it at once
  }
}

void scaleBegin() {
  if (xTaskCreatePinnedToCore(runTask, "scale", TASK_STACK_BYTES, nullptr, TASK_PRIORITY, &task, TASK_CORE) != pdPASS) {
    task = nullptr;   // no scale: the coffees stop on the flow sensors
  }
}

bool scaleTakeBattery(uint8_t &percent) {
  const int told = dot.batteryPercent();
  if (!feed.batteryDue(dot.isConnected(), told, millis())) {
    return false;
  }
  percent = (uint8_t)told;
  return true;
}

bool scaleTakeWeight(float &grams) {
  TimemoreDot::Reading reading;
  if (!dot.takeReading(reading) || !feed.weightsFlow()) {
    return false;
  }
  grams = reading.grams;
  taken++;
  return true;
}

void scaleTare() {
  tareRequest.ask(millis());
  if (task != nullptr) {
    xTaskNotifyGive(task);
  }
}

ScaleState scaleState() {
  const TimemoreDot::Reading reading = dot.reading();
  const bool connected = dot.isConnected();
  return {connected, connected && reading.sequence != 0, reading.grams, dot.batteryPercent(), taken.load(), TimemoreDot::stateName(dot.state())};
}

uint32_t scaleStackLeft() {
  return task != nullptr ? uxTaskGetStackHighWaterMark(task) : 0;
}
