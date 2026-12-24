// DfuProtocol.cpp: see DfuProtocol.h

#include "DfuProtocol.h"
#include <stdio.h>
#include <string.h>

namespace {
constexpr uint8_t TYPE_INTERFACE = 4;
constexpr uint8_t TYPE_DFU_FUNCTIONAL = 0x21;
constexpr uint8_t CLASS_APPLICATION = 0xFE;
constexpr uint8_t SUBCLASS_DFU = 0x01;
constexpr uint8_t PROTOCOL_DFU_MODE = 0x02;

constexpr uint8_t REQUEST_DETACH = 0;
constexpr uint8_t REQUEST_DNLOAD = 1;
constexpr uint8_t REQUEST_GETSTATUS = 3;
constexpr uint8_t REQUEST_CLRSTATUS = 4;
constexpr uint8_t REQUEST_ABORT = 6;

constexpr uint8_t STATE_IDLE = 2;
constexpr uint8_t STATE_DNLOAD_SYNC = 3;
constexpr uint8_t STATE_DNBUSY = 4;
constexpr uint8_t STATE_DNLOAD_IDLE = 5;
constexpr uint8_t STATE_ERROR = 10;

constexpr uint32_t POLL_MAX_MS = 1000;    // the device asks for the wait on 24 bits: a wrong value would sleep for hours
constexpr uint32_t BLOCK_MAX_MS = 5000;   // busy for longer than that with one block: a device that never ends

constexpr int DETACH_ASKS = 3;            // the restart into a sketch written whole is asked that many times
constexpr uint32_t LEAVE_MS = 3000;       // a device that restarts leaves the bus within that time...
constexpr uint32_t BOOTLOADER_MS = 10000; // ...and its bootloader is there within that one
constexpr uint32_t SKETCH_MS = 15000;     // the new sketch is on the USB
constexpr uint32_t VERSION_MS = 5000;     // and says its version, if it knows the question

constexpr uint32_t R4_RAM_START = 0x20000000;
constexpr uint32_t R4_RAM_END = 0x20008000;
constexpr uint32_t R4_SKETCH_START = 0x4000;
constexpr uint32_t R4_FLASH_END = 0x40000;

constexpr size_t PAGE_SIZE = 2048;   // what the bootloader erases and writes at once
constexpr size_t BLOCK_SIZE = 64;    // what it takes in one request

struct Status {
  uint8_t status = 0;     // 0: OK
  uint32_t pollMs = 0;    // wait this long before the next GETSTATUS
  uint8_t state = 0;
};

bool getStatus(DfuTransport &transport, Status &status) {
  uint8_t answer[6];
  if (!transport.in(REQUEST_GETSTATUS, 0, answer, sizeof(answer))) {
    return false;
  }
  status.status = answer[0];
  status.pollMs = answer[1] | (answer[2] << 8) | ((uint32_t)answer[3] << 16);
  status.state = answer[4];
  return true;
}

// How long to wait before the next GETSTATUS
uint32_t pollDelay(const Status &status) {
  if (status.pollMs == 0) {
    return 1;
  }
  return status.pollMs < POLL_MAX_MS ? status.pollMs : POLL_MAX_MS;
}

uint32_t word(const uint8_t *at) {
  return at[0] | (at[1] << 8) | ((uint32_t)at[2] << 16) | ((uint32_t)at[3] << 24);
}
}

bool findDfuInterface(const uint8_t *descriptor, size_t length, DfuInterface &found) {
  DfuInterface dfu;
  bool inDfu = false;   // the descriptors that follow belong to the DFU interface

  size_t at = 0;
  while (at + 2 <= length) {
    const uint8_t size = descriptor[at];
    const uint8_t type = descriptor[at + 1];
    if (size < 2 || at + size > length) {
      return false;
    }
    const uint8_t *d = descriptor + at;

    if (type == TYPE_INTERFACE && size >= 9) {
      // every alternate setting of the DFU interface (the R4: CodeFlash, DataFlash): the functional descriptor follows the last one
      inDfu = d[5] == CLASS_APPLICATION && d[6] == SUBCLASS_DFU && d[7] == PROTOCOL_DFU_MODE;
      dfu.interface = d[2];
    } else if (type == TYPE_DFU_FUNCTIONAL && size >= 7 && inDfu) {
      dfu.attributes = d[2];
      dfu.detachTimeoutMs = (uint16_t)(d[3] | (d[4] << 8));
      dfu.transferSize = (uint16_t)(d[5] | (d[6] << 8));
      if (dfu.transferSize == 0) {
        return false;
      }
      found = dfu;
      return true;
    }
    at += size;
  }
  return false;
}

// From any state to the idle one: an earlier error is cleared, an earlier download aborted
static const char *toIdle(DfuTransport &transport) {
  Status status;
  if (!getStatus(transport, status)) {
    return "the bootloader does not answer";
  }
  if (status.state == STATE_IDLE) {
    return nullptr;
  }
  transport.out(status.state == STATE_ERROR ? REQUEST_CLRSTATUS : REQUEST_ABORT, 0, nullptr, 0);
  if (!getStatus(transport, status) || status.state != STATE_IDLE) {
    return "the bootloader is not ready";
  }
  return nullptr;
}

static const char *writeBlock(DfuTransport &transport, uint16_t block, const uint8_t *data, uint16_t length) {
  if (!transport.out(REQUEST_DNLOAD, block, data, length)) {
    return "a block was refused";
  }
  // The device writes it: busy until then
  uint32_t waitedMs = 0;
  for (;;) {
    Status status;
    if (!getStatus(transport, status)) {
      return "no status after a block";
    }
    if (status.status != 0 || status.state == STATE_ERROR) {
      return "the bootloader reported an error while writing";
    }
    if (status.state == STATE_DNLOAD_IDLE) {
      return nullptr;
    }
    if ((status.state != STATE_DNBUSY && status.state != STATE_DNLOAD_SYNC) || waitedMs >= BLOCK_MAX_MS) {
      return "the bootloader did not finish a block";
    }
    const uint32_t delayMs = pollDelay(status);
    transport.sleepMs(delayMs);
    waitedMs += delayMs;
  }
}

// One whole page, 0xFF (erased flash) after the end of the image
static const char *writePage(DfuTransport &transport, size_t page, const uint8_t *image, size_t size) {
  for (size_t at = page * PAGE_SIZE; at < (page + 1) * PAGE_SIZE; at += BLOCK_SIZE) {
    uint8_t data[BLOCK_SIZE];
    memset(data, 0xFF, sizeof(data));
    if (at < size) {
      memcpy(data, image + at, size - at < BLOCK_SIZE ? size - at : BLOCK_SIZE);
    }
    const char *error = writeBlock(transport, (uint16_t)(at / BLOCK_SIZE), data, BLOCK_SIZE);
    if (error) {
      return error;
    }
  }
  return nullptr;
}

const char *dfuDownload(DfuTransport &transport, const DfuInterface &dfu, const uint8_t *image, size_t size, DfuProgress progress,
                        void *context) {
  if (size == 0 || size > R4_FLASH_END - R4_SKETCH_START) {
    return "nothing to write, or too big";
  }
  if (dfu.transferSize != BLOCK_SIZE) {
    return "not the bootloader of the Nano R4 (its blocks are not 64 bytes)";
  }
  const char *error = toIdle(transport);

  // The first page is erased first and written last: until then the bootloader finds no sketch and stays, whatever cuts the write
  if (!error) {
    error = writePage(transport, 0, nullptr, 0);
  }
  const size_t pages = (size + PAGE_SIZE - 1) / PAGE_SIZE;
  for (size_t written = 1; written <= pages && !error; written++) {
    error = writePage(transport, written % pages, image, size);   // 1, 2, ... the last one, then 0
    if (!error && progress) {
      progress(written, pages, context);
    }
  }

  // No empty block to end the download: the bootloader would program its last page, the first of the sketch, a second time without
  // an erase. Every page is already in the flash here.
  return error;
}

// The bootloader of the R4 takes DETACH in ANY state (no ABORT is needed after a write) and restarts the chip, which programs and
// erases nothing. The evidence is in bridge/README.md, "Why DETACH is enough".
bool dfuDetach(DfuTransport &transport, const DfuInterface &dfu) {
  return transport.out(REQUEST_DETACH, dfu.detachTimeoutMs, nullptr, 0);
}

template <typename Condition>
static bool waitFor(DfuTransport &transport, uint32_t ms, Condition condition) {
  for (uint32_t waited = 0; !condition(); waited += 50) {
    if (waited >= ms) {
      return false;
    }
    transport.sleepMs(50);
  }
  return true;
}

const char *dfuRestartBootloader(DfuTransport &transport, const DfuInterface &dfu) {
  const char *error = toIdle(transport);
  if (error) {
    return error;
  }
  // Block 0 erases the first page: with no sketch to start, the bootloader comes back. One byte, because a whole block could fill the
  // buffer and have its old content written in that page.
  const uint8_t erased = 0xFF;
  error = writeBlock(transport, 0, &erased, 1);
  if (error) {
    return error;
  }
  dfuDetach(transport, dfu);
  if (!waitFor(transport, LEAVE_MS, [&] { return !transport.present(); }) ||
      !waitFor(transport, BOOTLOADER_MS, [&] { return transport.present(); })) {
    return "the bootloader did not restart";
  }
  return nullptr;
}

static const char *const NOT_RESTARTED = "written whole, but the R4 stays in its bootloader: switch the machine off and on";

// One try, from the restart of the R4 to its new sketch: nullptr when it runs
static const char *tryUpdate(R4Link &r4, DfuTransport &transport, const DfuInterface &dfu, const R4Image &image, DfuProgress progress) {
  if (transport.present()) {
    // Already there: what an earlier write left in its buffer would shift the new one
    r4.say("restarting the bootloader of the R4");
    const char *error = dfuRestartBootloader(transport, dfu);
    if (error) {
      return error;
    }
  } else {
    r4.say("restarting the R4 into its bootloader");
    if (!r4.rebootToBootloader()) {
      return "the R4 is gone";
    }
    if (!waitFor(transport, BOOTLOADER_MS, [&] { return transport.present(); })) {
      return "the bootloader of the R4 did not come";
    }
  }

  r4.say("writing");
  const char *error = dfuDownload(transport, dfu, image.data, image.size, progress, nullptr);
  if (error) {
    return error;
  }
  r4.say("written, the R4 restarts");
  bool left = false;
  for (int asked = 0; asked < DETACH_ASKS && !left; asked++) {
    dfuDetach(transport, dfu);
    left = waitFor(transport, LEAVE_MS, [&] { return !transport.present(); });
  }
  if (!left) {
    return NOT_RESTARTED;
  }
  if (!waitFor(transport, SKETCH_MS, [&] { return r4.running(); })) {
    return "written, but the R4 did not start";
  }

  if (strcmp(image.version, UNKNOWN_VERSION) == 0) {
    return nullptr;   // any image is accepted: this one has nothing to compare
  }
  for (uint32_t waited = 0; waited < VERSION_MS; waited += 500) {
    r4.askVersion();
    transport.sleepMs(500);
    if (strcmp(r4.version(), image.version) == 0) {
      return nullptr;
    }
  }
  // Silent: a firmware that does not know the question. It is on the USB, which is enough. Only another version is a failure.
  return strcmp(r4.version(), UNKNOWN_VERSION) == 0 ? nullptr : "the R4 answers another version";
}

bool updateR4(R4Link &r4, DfuTransport &transport, const DfuInterface &dfu, const R4Image &image, int &tries, DfuProgress progress) {
  while (tries < R4_UPDATE_TRIES) {
    // Counted before anything is asked: a bootloader that never opens, or a restart of the bridge, uses a try too
    tries++;
    r4.saveTries();
    const char *error = tryUpdate(r4, transport, dfu, image, progress);
    if (!error) {
      r4.say("done: the R4 runs its new firmware");
      return true;
    }
    if (error == NOT_RESTARTED) {
      // Another try would begin by erasing the start of a sketch that is good: the next power-up starts it
      tries = R4_UPDATE_TRIES;
      r4.say(error);
      return false;
    }

    // An error on the USB may take the bootloader away for a moment
    waitFor(transport, LEAVE_MS, [&] { return transport.present() || r4.running(); });
    const bool last = tries >= R4_UPDATE_TRIES;
    const char *next = transport.present() ? (last ? "dropped, the R4 waits in its bootloader: send the update again" : "tried again now")
                       : r4.running()      ? (last ? "dropped, the R4 runs: send the update again" : "tried again at the next start of the machine")
                       : last              ? "dropped. Machine on: double tap the reset of the R4, send again"
                                           : "tried again when the R4 is back. Machine on: double tap its reset";
    char text[160];
    snprintf(text, sizeof(text), "try %d of %d failed: %s; %s", tries, R4_UPDATE_TRIES, error, next);
    r4.say(text);
    if (!transport.present()) {
      return false;
    }
  }
  return false;
}

const char *checkR4Image(const uint8_t *image, size_t size) {
  if (size < 1024) {
    return "too small for a sketch";
  }
  if (size > R4_FLASH_END - R4_SKETCH_START) {
    return "too big for the Nano R4";
  }
  const uint32_t stack = word(image);
  const uint32_t reset = word(image + 4);
  if (stack <= R4_RAM_START || stack > R4_RAM_END) {
    return "not a Nano R4 sketch (its stack is not in the RAM)";
  }
  if ((reset & 1) == 0 || reset < R4_SKETCH_START || reset >= R4_SKETCH_START + size) {
    return "not a Nano R4 sketch (its start is not in the image placed at 0x4000)";
  }
  return nullptr;
}

static bool isVersionChar(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '.' || c == ':' || c == '+' ||
         c == '_' || c == '-';
}

// Copies text[0..length) if it is a version that fits: false otherwise (nothing usable written)
static bool copyVersion(const char *text, size_t length, char *version, size_t versionSize) {
  if (length == 0 || length >= versionSize || length >= VERSION_SIZE) {
    return false;
  }
  for (size_t i = 0; i < length; i++) {
    if (!isVersionChar(text[i])) {
      return false;
    }
  }
  memcpy(version, text, length);
  version[length] = '\0';
  return true;
}

bool findImageVersion(const uint8_t *image, size_t size, char *version, size_t versionSize) {
  static const char TAG[] = "COFFEE_VERSION=";
  const size_t tagLength = sizeof(TAG) - 1;
  for (size_t at = 0; at + tagLength < size; at++) {
    if (image[at] != (uint8_t)TAG[0] || memcmp(image + at, TAG, tagLength) != 0) {
      continue;
    }
    const char *text = reinterpret_cast<const char *>(image + at + tagLength);
    const size_t room = size - at - tagLength;
    size_t length = 0;
    while (length < room && length < VERSION_SIZE && text[length] != '\0') {
      length++;
    }
    if (length < room && text[length] == '\0' && copyVersion(text, length, version, versionSize)) {
      return true;
    }
  }
  return false;
}

bool parseVersionLine(const char *line, size_t length, char *version, size_t versionSize) {
  static const char HEAD[] = "VERSION ";
  const size_t headLength = sizeof(HEAD) - 1;
  if (length <= headLength || memcmp(line, HEAD, headLength) != 0) {
    return false;
  }
  return copyVersion(line + headLength, length - headLength, version, versionSize);
}
