/*
  UsbCdcHost: the ESP32-S3 as USB HOST of one CDC-ACM serial device (here the Arduino Nano R4), on the ESP-IDF USB host library.
  It waits for the device, opens it at 115200 baud with DTR set, gives what it receives to a callback, and starts again after an
  unplug. The USB port of the chip then no longer carries Serial or the upload: build with ARDUINO_USB_CDC_ON_BOOT=0.

  Threads: the callback runs in the USB task, keep it short. write() may be called from any other task, one at a time.
*/

#pragma once
#include <Arduino.h>
#include <usb/usb_host.h>
#include "CdcDescriptor.h"

class UsbCdcHost {
  public:
    typedef void (*DataCallback)(const uint8_t *data, size_t length);

    // Starts the USB host. Only the device with this vendor and product is opened.
    bool begin(uint16_t vendor, uint16_t product, DataCallback onData);

    bool isConnected() const { return connected_; }

    // False if there is no device or if it did not take the bytes within a second. 64 bytes at most.
    bool write(const uint8_t *data, size_t length);

  private:
    static void libraryTask(void *self);
    static void clientTask(void *self);
    static void onClientEvent(const usb_host_client_event_msg_t *event, void *self);
    static void onControlDone(usb_transfer_t *transfer);
    static void onInDone(usb_transfer_t *transfer);
    static void onOutDone(usb_transfer_t *transfer);

    void openDevice(uint8_t address);
    void closeDevice();
    bool sendControl(uint8_t request, uint16_t value, const uint8_t *data, uint16_t length);

    uint16_t vendor_ = 0;
    uint16_t product_ = 0;
    DataCallback onData_ = nullptr;

    usb_host_client_handle_t client_ = nullptr;
    usb_device_handle_t device_ = nullptr;
    CdcInterface cdc_;

    usb_transfer_t *control_ = nullptr;   // the transfers are allocated once and kept
    usb_transfer_t *in_ = nullptr;
    usb_transfer_t *out_ = nullptr;
    SemaphoreHandle_t outDone_ = nullptr;

    volatile uint8_t newAddress_ = 0;     // a device to look at (0: none)
    volatile bool gone_ = false;
    volatile bool connected_ = false;     // configured: reading and writing are possible
    volatile bool controlBusy_ = false;
    volatile bool inBusy_ = false;
    volatile bool outBusy_ = false;
};
