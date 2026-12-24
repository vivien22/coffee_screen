// The bootloader of the Nano R4, simulated for test_dfu.cpp. It follows the shipped binary (bootloaders/NANOR4/dfu_nano.hex,
// disassembled) and its sources (arduino-renesas-bootloader, TinyUSB 0.17 dfu_device.c), oddities included:
// - DETACH restarts the chip in any state: neither TinyUSB nor the callback looks at it (bridge/README.md, "Why DETACH is enough");
// - a sketch is started if its first word looks like a stack (0x20......): nothing else is checked;
// - blocks gather in a 2 KB buffer in their order of arrival. The NUMBER of the block that fills it says which page is written;
// - a page is erased when the block that starts it arrives, and only then;
// - only a full page or a restart empties the buffer: not ABORT, CLRSTATUS or the end of a download;
// - the empty block that ends a download writes the buffer once more, whatever it holds;
// - the errors of the flash are not reported: every status is OK.

#pragma once
#include <stdint.h>
#include <string.h>
#include <vector>
#include "../lib/UsbCdcHost/src/DfuProtocol.h"

class FakeBootloader : public DfuTransport {
  public:
    static const size_t PAGE = 2048;
    static const size_t UNIT = 8;   // the flash is programmed 8 bytes at a time, from the start of the page

    std::vector<uint8_t> flash;   // from 0x4000, where the sketch is
    size_t fill = 0;              // bytes waiting in the buffer
    uint8_t state = 2;
    bool inBootloader = false;
    bool powered = true;

    // What goes wrong
    long requestsLeft = -1;       // the cut comes at that request (-1: never)...
    long flashStepsLeft = -1;     // ...or at that erase or program step
    bool cutsPower = true;        // the machine is switched off; false: the bridge restarts, the R4 stays powered
    bool bridgeDown = false;
    int failAtBlock = -1;         // an error status on that block
    bool neverEnds = false;       // busy for ever
    int detachesIgnored = 0;      // that many DETACH are answered, without a restart
    uint32_t pollMs = 0;

    // What must never happen
    bool overflowed = false;      // more than 2 KB put in the buffer
    bool programmedTwice = false; // a unit programmed without an erase

    uint32_t now = 0;
    long requests = 0;
    long flashSteps = 0;

    FakeBootloader() : flash(0x3C000, 0xFF), buffer_(PAGE, 0) {}

    void load(const std::vector<uint8_t> &image) { std::copy(image.begin(), image.end(), flash.begin()); }

    bool holds(const std::vector<uint8_t> &image) const { return memcmp(flash.data(), image.data(), image.size()) == 0; }

    bool startsSketch() const { return flash[3] == 0x20; }

    void restart(bool stayInBootloader = false) {
      fill = 0;
      state = 2;
      inBootloader = stayInBootloader || !startsSketch();
      readyAt_ = now + 700;
    }

    void switchOn() {
      requestsLeft = flashStepsLeft = -1;
      powered = true;
      restart();
      now += 700;
    }

    void bridgeStarts() {
      requestsLeft = -1;
      bridgeDown = false;
    }

    bool reachable() const { return powered && !bridgeDown && now >= readyAt_; }

    bool present() override { return reachable() && inBootloader; }
    void sleepMs(uint32_t ms) override { now += ms; }

    bool out(uint8_t request, uint16_t value, const uint8_t *data, uint16_t length) override {
      if (!arrives()) return false;
      if (request == 0) {                                                    // DETACH, in any state
        if (detachesIgnored > 0) detachesIgnored--;
        else restart();
        return true;
      }
      if (request == 4 || request == 6) { state = 2; return true; }          // CLRSTATUS, ABORT: the buffer stays as it is
      if (request != 1 || length > 64 || (state != 2 && state != 5)) return false;
      if (length == 0) { state = 6; toDo_ = true; return true; }
      block_ = value;
      block64_.assign(data, data + length);
      state = 3;
      toDo_ = true;
      return true;
    }

    // The flash is written after the answer to the first GETSTATUS that follows a block
    bool in(uint8_t request, uint16_t, uint8_t *answer, uint16_t length) override {
      if (request != 3 || length != 6 || !arrives()) return false;
      memset(answer, 0, 6);
      answer[1] = (uint8_t)pollMs;
      answer[2] = (uint8_t)(pollMs >> 8);
      answer[3] = (uint8_t)(pollMs >> 16);
      if (state == 3 && (int)block_ == failAtBlock) state = 10;
      if (state == 10) answer[0] = 0x0A;
      if (state == 3) {
        answer[4] = toDo_ ? 4 : 5;
        if (!toDo_) state = 5;
        else if (!neverEnds) takeBlock();
      } else if (state == 6) {
        answer[4] = toDo_ ? 7 : 2;
        if (!toDo_) state = 2;
        else writePage();
      } else {
        answer[4] = state;
        return true;
      }
      if (!neverEnds) toDo_ = false;
      return true;
    }

  private:
    std::vector<uint8_t> buffer_;
    std::vector<uint8_t> block64_;
    uint16_t block_ = 0;
    bool toDo_ = false;
    uint32_t readyAt_ = 0;

    bool arrives() {
      if (!present()) return false;
      if (requestsLeft == 0) { cut(); return false; }
      if (requestsLeft > 0) requestsLeft--;
      requests++;
      return true;
    }

    void cut() {
      if (cutsPower) powered = false;
      else bridgeDown = true;
    }

    bool flashStep() {
      if (flashStepsLeft == 0) cut();
      if (!powered) return false;
      if (flashStepsLeft > 0) flashStepsLeft--;
      flashSteps++;
      return true;
    }

    void takeBlock() {
      const size_t at = (size_t)block_ * 64;
      if (at >= flash.size()) return;   // past the end of the flash
      if (at % PAGE == 0) {
        if (!flashStep()) return;
        memset(&flash[at], 0xFF, PAGE);
      }
      if (fill + block64_.size() > PAGE) { overflowed = true; return; }
      memcpy(&buffer_[fill], block64_.data(), block64_.size());
      fill += block64_.size();
      if (fill == PAGE) {
        writePage();
        fill = 0;
      }
    }

    void writePage() {
      const size_t page = (size_t)block_ * 64 / PAGE * PAGE;
      if (page >= flash.size()) return;
      for (size_t at = 0; at < PAGE; at += UNIT) {
        if (!flashStep()) return;
        for (size_t i = at; i < at + UNIT; i++) {
          if (flash[page + i] != 0xFF) programmedTwice = true;
          flash[page + i] &= buffer_[i];
        }
      }
    }
};

// The whole R4, for updateR4(): a sketch that is one of two whole images runs and answers its version; anything else that starts is a
// crash, without USB.
class FakeR4 : public FakeBootloader, public R4Link {
  public:
    std::vector<uint8_t> old, image;   // "old" and "new" are their versions

    bool bootloaderOpens = true;
    bool answers = true;
    bool mute = false;                 // the sketch never comes on the USB
    std::vector<int> saved;            // the tries, at each saveTries()
    const int *tries = nullptr;
    char last[160] = "";
    bool textTooLong = false;

    bool present() override { return FakeBootloader::present() && bootloaderOpens; }
    bool running() override { return reachable() && !inBootloader && !mute && (holds(old) || holds(image)); }
    bool rebootToBootloader() override {
      if (!running()) return false;
      restart(true);
      return true;
    }
    void askVersion() override { version_ = !running() || !answers ? "unknown" : holds(image) ? "new" : "old"; }
    const char *version() override { return version_; }
    void saveTries() override { saved.push_back(*tries); }
    void say(const char *text) override {
      if (strlen(text) >= sizeof(last) - 1) textTooLong = true;   // full: probably cut
      strncpy(last, text, sizeof(last) - 1);
    }

  private:
    const char *version_ = "unknown";
};
