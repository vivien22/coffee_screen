// UsbConsoleXiao.cpp: see UsbConsoleXiao.h
#include "UsbConsoleXiao.h"
#include "../ConsoleOut.h"
#include <Arduino.h>

// The Nano R4 has 256 bytes each way, and holds the computer back when it is late. HWCDC does not: what arrives with its queue full is
// lost (hw_cdc_isr_handler()). So more room for what is received: some 1 s of the weights of the scale, with a settings line in the middle.
static const size_t RECEIVE_BYTES = 1024;
static const size_t SEND_BYTES = 1024;

static const int ROOM_WITHOUT_COMPUTER = 1024;   // more than any line: whole lines (consoleWriteLineNow()) are "written" too

class UsbSerialJtag : public ConsoleDestination {
  public:
    // (bool)Serial: a computer is there (it sends its start of frame every ms) and has taken something from the port once
    int room() override { return Serial ? Serial.availableForWrite() : ROOM_WITHOUT_COMPUTER; }

    void write(const uint8_t *text, size_t size) override {
      if (Serial) {
        Serial.write(text, size);
      }
    }

    void flush() override {}
};
static UsbSerialJtag usb;

ConsoleDestination &usbConsole() {
  return usb;
}

void usbConsoleBegin() {
  Serial.setRxBufferSize(RECEIVE_BYTES);
  Serial.setTxBufferSize(SEND_BYTES);
  Serial.setTxTimeoutMs(1);   // (never 0: write() could then never return, see UsbConsoleXiao.h)
  consoleSetDestination(&usb);
}
