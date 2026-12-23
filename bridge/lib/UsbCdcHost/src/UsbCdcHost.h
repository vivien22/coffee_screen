/*
  UsbCdcHost: the ESP32-S3 as USB HOST of one CDC-ACM serial device (here the Arduino Nano R4), on the ESP-IDF USB host library.
  It waits for the device, opens it at 115200 baud with DTR set, gives what it receives to a callback, and starts again after an
  unplug, or after a reading that failed while the device is still plugged (it is closed and opened again, REOPENS_MAX times in a row
  at most). The USB port of the chip then no longer carries Serial or the upload: build with ARDUINO_USB_CDC_ON_BOOT=0.

  Threads: the callback runs in the USB task, keep it short. write() may be called from any other task, one at a time.

  Firmware update: with setDfuProduct(), the bootloader of the device (same vendor, that product) is opened too, never as a serial
  line: isInBootloader() then, and control() talks to its DFU interface (DfuProtocol.h). rebootToBootloader() sends it there from the
  serial line (1200 baud with DTR low, the Arduino way).
*/

#pragma once
#include <Arduino.h>
#include <usb/usb_host.h>
#include "CdcDescriptor.h"
#include "DfuProtocol.h"

class UsbCdcHost {
  public:
    typedef void (*DataCallback)(const uint8_t *data, size_t length);

    // Starts the USB host. Only the device with this vendor and product is opened.
    bool begin(uint16_t vendor, uint16_t product, DataCallback onData);

    bool isConnected() const { return connected_; }

    // How many times the serial device was opened. In the callback, a new count tells that what came before was cut.
    uint32_t connections() const { return connections_; }

    // False if there is no device or if it did not take the bytes within a second. 64 bytes at most.
    bool write(const uint8_t *data, size_t length);

    // The bootloader of the device, opened for an update (0: never)
    void setDfuProduct(uint16_t product) { dfuProduct_ = product; }
    bool isInBootloader() const { return dfuReady_; }
    const DfuInterface &dfuInterface() const { return dfu_; }

    // What happened last on the USB, for a diagnostic page ("2341:0374 opened as DFU"...)
    const char *status() const { return status_; }

    // The serial device restarts into its bootloader. False if it is not connected.
    bool rebootToBootloader();

    // A control request on the open device, waited for (never from the callback). requestType 0x21: class, to the interface, out;
    // 0xA1: in, the answer copied into data. 1024 bytes at most.
    bool control(uint8_t requestType, uint8_t request, uint16_t value, uint16_t index, uint8_t *data, uint16_t length,
                 uint32_t timeoutMs);

  private:
    static void libraryTask(void *self);
    static void clientTask(void *self);
    static void onClientEvent(const usb_host_client_event_msg_t *event, void *self);
    static void onControlDone(usb_transfer_t *transfer);
    static void onInDone(usb_transfer_t *transfer);
    static void onOutDone(usb_transfer_t *transfer);
    static void onRequestDone(usb_transfer_t *transfer);

    void openDevice(uint8_t address);
    void closeDevice();
    void readFailed();
    bool sendControl(uint8_t request, uint16_t value, const uint8_t *data, uint16_t length);

    uint16_t vendor_ = 0;
    uint16_t product_ = 0;
    uint16_t dfuProduct_ = 0;
    DataCallback onData_ = nullptr;

    usb_host_client_handle_t client_ = nullptr;
    usb_device_handle_t device_ = nullptr;
    CdcInterface cdc_;
    DfuInterface dfu_;
    char status_[80] = "no device yet";
    void setStatus(const char *what, const usb_device_desc_t *device);
    uint8_t claimed_ = 0;                 // the interface claimed: released at the close
    uint8_t address_ = 0;                 // of the device that is open: to open it again after a reading that failed
    uint8_t reopenAddress_ = 0;           // a device to open again once it is closed (0: none)
    uint32_t reopenAtMs_ = 0;
    uint8_t reopens_ = 0;                 // in a row, with nothing read in between
    const char *closeStatus_ = nullptr;   // why the device is closed while it is still plugged (nullptr: it is gone)

    usb_transfer_t *control_ = nullptr;   // the transfers are allocated once and kept
    usb_transfer_t *in_ = nullptr;
    usb_transfer_t *out_ = nullptr;
    SemaphoreHandle_t outDone_ = nullptr;
    usb_transfer_t *request_ = nullptr;   // control(): its own transfer, one at a time
    SemaphoreHandle_t requestDone_ = nullptr;
    SemaphoreHandle_t requestLock_ = nullptr;
    SemaphoreHandle_t writeLock_ = nullptr;   // write() and closeDevice(): the handle is never closed under a write being submitted

    volatile uint8_t newAddress_ = 0;     // a device to look at (0: none)
    volatile bool gone_ = false;
    volatile bool connected_ = false;     // configured: reading and writing are possible
    volatile uint32_t connections_ = 0;
    volatile bool controlBusy_ = false;
    volatile bool inBusy_ = false;
    volatile bool outBusy_ = false;
    volatile bool requestBusy_ = false;
    volatile bool dfuReady_ = false;      // the bootloader is open, its DFU interface claimed
};
