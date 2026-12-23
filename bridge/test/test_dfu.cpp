// Host test of DfuProtocol: ./test/run.sh

#include <stdio.h>
#include <string.h>
#include <vector>
#include "../lib/UsbCdcHost/src/DfuProtocol.h"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { printf("FAILED line %d: %s\n", __LINE__, #c); failures++; } } while (0)

// The bootloader of the Nano R4, as it describes itself ("Nano R4 DFU", read from bootloaders/NANOR4/dfu_nano.hex)
static const uint8_t BOOTLOADER[] = {
  9, 2, 27, 0, 1, 1, 0, 0x80, 50,             // configuration
  9, 4, 0, 0, 0, 0xFE, 1, 2, 4,               // DFU interface 0, DFU mode
  9, 0x21, 0x07, 0xE8, 0x03, 0x40, 0x00, 0x01, 0x01,
};
// The same with its two alternate settings (alt 0 CodeFlash, alt 1 DataFlash): the functional descriptor comes after the second
static const uint8_t BOOTLOADER_TWO_ALTS[] = {
  9, 2, 36, 0, 1, 1, 0, 0x80, 50,
  9, 4, 0, 0, 0, 0xFE, 1, 2, 4,
  9, 4, 0, 1, 0, 0xFE, 1, 2, 5,
  9, 0x21, 0x07, 0xE8, 0x03, 0x40, 0x00, 0x01, 0x01,
};
// The sketch: a DFU runtime interface only (protocol 1), not one to download to
static const uint8_t SKETCH_RUNTIME[] = {
  9, 2, 27, 0, 1, 1, 0, 0x80, 50,
  9, 4, 2, 0, 0, 0xFE, 1, 1, 0,
  9, 0x21, 0x0D, 0xE8, 3, 0, 16, 1, 1,
};

// A DFU device: keeps the blocks where it should, answers busy a few times per block
class FakeDevice : public DfuTransport {
  public:
    std::vector<uint8_t> flash;
    uint8_t state = 2;
    int busyLeft = 0;
    int busyPerBlock = 2;
    uint32_t pollMs = 5;
    int failAtBlock = -1;      // answers an error status on that block
    uint16_t transferSize = 64;
    bool detached = false;
    bool ended = false;
    uint32_t slept = 0;
    int manifestSteps = 2;
    bool resetsAtEnd = false;   // no status after the last block, and it leaves the bus: the image was kept
    bool silentAtEnd = false;   // no status after the last block, and it stays: nothing says the image was kept
    bool onBus = true;
    bool loseStatusOnce = false;   // the first status after the last block is lost, then the image is kept
    bool present() override { return onBus; }

    bool out(uint8_t request, uint16_t value, const uint8_t *data, uint16_t length) override {
      if (request == 1) {   // DNLOAD
        if (state != 2 && state != 5) { state = 10; return false; }
        if (length == 0) { ended = true; state = 6; return true; }
        if ((int)value == failAtBlock) { state = 10; return true; }
        const size_t at = (size_t)value * transferSize;
        if (flash.size() < at + length) flash.resize(at + length, 0xFF);
        memcpy(&flash[at], data, length);
        state = 3;
        busyLeft = busyPerBlock;
        return true;
      }
      if (request == 0) { detached = true; return true; }
      if (request == 4 || request == 6) { state = 2; return true; }
      return false;
    }

    bool in(uint8_t request, uint16_t, uint8_t *data, uint16_t length) override {
      if (request != 3 || length != 6) return false;
      if (ended && (resetsAtEnd || silentAtEnd)) { if (resetsAtEnd) onBus = false; return false; }
      if (ended && loseStatusOnce) { loseStatusOnce = false; state = 8; return false; }   // then MANIFEST_WAIT_RESET
      if (state == 3 || state == 4) {
        if (busyLeft > 0) { busyLeft--; state = 4; } else { state = 5; }
      } else if (state == 6 || state == 7) {
        if (manifestSteps-- > 0) state = 7; else state = 2;
      }
      memset(data, 0, 6);
      data[0] = state == 10 ? 0x0A : 0;
      data[1] = (uint8_t)pollMs;
      data[2] = (uint8_t)(pollMs >> 8);
      data[3] = (uint8_t)(pollMs >> 16);
      data[4] = state;
      return true;
    }

    void sleepMs(uint32_t ms) override { slept += ms; }
};

static size_t lastDone = 0;
static void progress(size_t done, size_t, void *) { lastDone = done; }

int main() {
  DfuInterface dfu;
  CHECK(findDfuInterface(BOOTLOADER, sizeof(BOOTLOADER), dfu));
  CHECK(dfu.interface == 0 && dfu.transferSize == 64 && dfu.detachTimeoutMs == 1000 && dfu.attributes == 7);
  DfuInterface two;
  CHECK(findDfuInterface(BOOTLOADER_TWO_ALTS, sizeof(BOOTLOADER_TWO_ALTS), two) && two.interface == 0 && two.transferSize == 64);
  CHECK(!findDfuInterface(SKETCH_RUNTIME, sizeof(SKETCH_RUNTIME), dfu));
  CHECK(!findDfuInterface(BOOTLOADER, 20, dfu));
  findDfuInterface(BOOTLOADER, sizeof(BOOTLOADER), dfu);

  // An image of 175740 bytes (the size of the coffee machine firmware), not a multiple of 64: written whole, in place
  std::vector<uint8_t> image(175740);
  for (size_t i = 0; i < image.size(); i++) image[i] = (uint8_t)(i * 7 + (i >> 8));
  FakeDevice device;
  CHECK(dfuDownload(device, dfu, image.data(), image.size(), progress, nullptr) == nullptr);
  CHECK(device.flash.size() == image.size() && memcmp(device.flash.data(), image.data(), image.size()) == 0);
  CHECK(device.ended && device.state == 2 && lastDone == image.size());
  CHECK(device.slept > 0);   // the poll timeouts were waited
  CHECK(dfuDetach(device, dfu) && device.detached);

  // No status after the end: done only if the device left the bus (it resets with its image); still there and silent: an error
  FakeDevice resetting;
  resetting.resetsAtEnd = true;
  CHECK(dfuDownload(resetting, dfu, image.data(), 1000, nullptr, nullptr) == nullptr);
  FakeDevice silent;
  silent.silentAtEnd = true;
  CHECK(dfuDownload(silent, dfu, image.data(), 1000, nullptr, nullptr) != nullptr && silent.onBus);
  // one status lost, the next one says the image is kept: done
  FakeDevice lostOnce;
  lostOnce.loseStatusOnce = true;
  CHECK(dfuDownload(lostOnce, dfu, image.data(), 1000, nullptr, nullptr) == nullptr);

  // A device left in error by an earlier attempt is cleared first
  FakeDevice dirty;
  dirty.state = 10;
  CHECK(dfuDownload(dirty, dfu, image.data(), 1000, nullptr, nullptr) == nullptr);

  // An error while writing is reported, and nothing goes on
  FakeDevice failing;
  failing.failAtBlock = 10;
  CHECK(dfuDownload(failing, dfu, image.data(), image.size(), nullptr, nullptr) != nullptr);
  CHECK(!failing.ended);

  // A device that stays busy: the download gives up
  FakeDevice stuck;
  stuck.busyPerBlock = 1000000;
  CHECK(dfuDownload(stuck, dfu, image.data(), 64, nullptr, nullptr) != nullptr);

  // A wrong poll time (24 bits: up to 4.6 hours) is waited 1 s at most
  FakeDevice wrongPoll;
  wrongPoll.pollMs = 0xFFFFFF;
  CHECK(dfuDownload(wrongPoll, dfu, image.data(), 64, nullptr, nullptr) == nullptr);
  CHECK(wrongPoll.slept > 0 && wrongPoll.slept <= 10000);

  // The checks of a Nano R4 sketch: the real start of coffee_screen (stack 0x20007f00, reset 0x1ef99)
  std::vector<uint8_t> sketch(175740, 0);
  const uint8_t start[8] = {0x00, 0x7F, 0x00, 0x20, 0x99, 0xEF, 0x01, 0x00};
  memcpy(sketch.data(), start, 8);
  CHECK(checkR4Image(sketch.data(), sketch.size()) == nullptr);
  CHECK(checkR4Image(sketch.data(), 500) != nullptr);              // too small
  CHECK(checkR4Image(sketch.data(), 0x3C001) != nullptr);          // too big
  sketch[3] = 0x08;                                                 // stack not in the RAM (an ESP32 image, a text file...)
  CHECK(checkR4Image(sketch.data(), sketch.size()) != nullptr);
  sketch[3] = 0x20;
  sketch[4] = 0x98;                                                 // even: not a Thumb address
  CHECK(checkR4Image(sketch.data(), sketch.size()) != nullptr);
  sketch[4] = 0x99;
  sketch[6] = 0x00;                                                 // 0xef99: inside, still fine
  CHECK(checkR4Image(sketch.data(), sketch.size()) == nullptr);
  sketch[5] = 0x01; sketch[6] = 0x00;                               // 0x0199: in the bootloader
  CHECK(checkR4Image(sketch.data(), sketch.size()) != nullptr);

  // The version of an image: "COFFEE_VERSION=" then the text, ended by a zero
  char version[VERSION_SIZE];
  std::vector<uint8_t> tagged(4096, 0xFF);
  const char tag[] = "COFFEE_VERSION=2fa2b4e+dirty 2026-12-09";
  memcpy(tagged.data() + 3000, tag, sizeof(tag));                   // with its zero
  CHECK(findImageVersion(tagged.data(), tagged.size(), version, sizeof(version)));
  CHECK(strcmp(version, "2fa2b4e+dirty 2026-12-09") == 0);
  CHECK(!findImageVersion(tagged.data(), 3000 + sizeof(tag) - 1, version, sizeof(version)));   // cut before its zero
  CHECK(!findImageVersion(sketch.data(), sketch.size(), version, sizeof(version)));          // no version (an older firmware)
  CHECK(!findImageVersion(tagged.data(), tagged.size(), version, 8));                         // does not fit
  tagged[3000 + 20] = '"';                                          // a quote: refused (it goes into the JSON)
  CHECK(!findImageVersion(tagged.data(), tagged.size(), version, sizeof(version)));
  std::vector<uint8_t> empty(64, 0);
  memcpy(empty.data() + 10, "COFFEE_VERSION=", 15);                 // an empty version, then a good one further on
  memcpy(empty.data() + 30, "COFFEE_VERSION=abc", 18);
  CHECK(findImageVersion(empty.data(), empty.size(), version, sizeof(version)) && strcmp(version, "abc") == 0);

  // The answer of the R4 to v
  CHECK(parseVersionLine("VERSION 2fa2b4e", 15, version, sizeof(version)) && strcmp(version, "2fa2b4e") == 0);
  CHECK(!parseVersionLine("VERSION ", 8, version, sizeof(version)));
  CHECK(!parseVersionLine("VERSIONS x", 10, version, sizeof(version)));
  CHECK(!parseVersionLine("TARE", 4, version, sizeof(version)));
  CHECK(!parseVersionLine("VERSION a{b", 11, version, sizeof(version)));

  printf(failures ? "DFU: %d FAILURE(S)\n" : "DFU: all tests passed\n", failures);
  return failures ? 1 : 0;
}
