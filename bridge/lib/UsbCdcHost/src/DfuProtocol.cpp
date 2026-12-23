// DfuProtocol.cpp: see DfuProtocol.h

#include "DfuProtocol.h"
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
constexpr uint8_t STATE_MANIFEST_SYNC = 6;
constexpr uint8_t STATE_MANIFEST = 7;
constexpr uint8_t STATE_MANIFEST_WAIT_RESET = 8;
constexpr uint8_t STATE_ERROR = 10;

constexpr int WAITS_MAX = 2000;   // GETSTATUS answers "busy" this many times at most: a device that never ends
constexpr uint32_t POLL_MAX_MS = 1000;   // the device asks for the wait on 24 bits: a wrong value would sleep for hours
constexpr int GONE_WAITS = 30;   // x 100 ms: how long a device that resets takes to leave the bus

constexpr uint32_t R4_RAM_START = 0x20000000;
constexpr uint32_t R4_RAM_END = 0x20008000;
constexpr uint32_t R4_SKETCH_START = 0x4000;
constexpr uint32_t R4_FLASH_END = 0x40000;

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

const char *dfuDownload(DfuTransport &transport, const DfuInterface &dfu, const uint8_t *image, size_t size, DfuProgress progress,
                        void *context) {
  if (size == 0 || dfu.transferSize == 0) {
    return "nothing to write";
  }
  if ((size + dfu.transferSize - 1) / dfu.transferSize > 0xFFFF) {
    return "the image is too big for DFU";
  }

  // From the idle state: an earlier error is cleared, an earlier download aborted
  Status status;
  if (!getStatus(transport, status)) {
    return "the bootloader does not answer";
  }
  if (status.state == STATE_ERROR) {
    transport.out(REQUEST_CLRSTATUS, 0, nullptr, 0);
  } else if (status.state != STATE_IDLE) {
    transport.out(REQUEST_ABORT, 0, nullptr, 0);
  }
  if (status.state != STATE_IDLE && (!getStatus(transport, status) || status.state != STATE_IDLE)) {
    return "the bootloader is not ready";
  }

  uint16_t block = 0;
  for (size_t done = 0; done < size; block++) {
    const uint16_t length = size - done < dfu.transferSize ? (uint16_t)(size - done) : dfu.transferSize;
    if (!transport.out(REQUEST_DNLOAD, block, image + done, length)) {
      return "a block was refused";
    }
    // The device writes it: busy until then
    for (int wait = 0;; wait++) {
      if (!getStatus(transport, status)) {
        return "no status after a block";
      }
      if (status.status != 0 || status.state == STATE_ERROR) {
        return "the bootloader reported an error while writing";
      }
      if (status.state == STATE_DNLOAD_IDLE) {
        break;
      }
      if ((status.state != STATE_DNBUSY && status.state != STATE_DNLOAD_SYNC) || wait >= WAITS_MAX) {
        return "the bootloader did not finish a block";
      }
      transport.sleepMs(pollDelay(status));
    }
    done += length;
    if (progress) {
      progress(done, size, context);
    }
  }

  // An empty block ends the download: the device checks and keeps the image (manifestation)
  if (!transport.out(REQUEST_DNLOAD, block, nullptr, 0)) {
    return "the end of the download was refused";
  }
  for (int wait = 0; wait < WAITS_MAX; wait++) {
    if (!getStatus(transport, status)) {
      // No status: done only if the device went away (it resets once its image is kept). Still there and silent: the image may
      // not have been accepted, so it is not reported as written (the DETACH would start a sketch that is not there).
      for (int gone = 0; gone < GONE_WAITS && transport.present(); gone++) {
        transport.sleepMs(100);
      }
      if (!transport.present()) {
        return nullptr;
      }
      if (!getStatus(transport, status)) {
        return "no status from the bootloader after the download (the R4 waits in its bootloader: send the update again)";
      }
      // a status lost once: this one is judged below like any other
    }
    if (status.status != 0 || status.state == STATE_ERROR) {
      return "the bootloader refused the image";
    }
    if (status.state == STATE_IDLE || status.state == STATE_MANIFEST_WAIT_RESET) {
      return nullptr;
    }
    if (status.state != STATE_MANIFEST_SYNC && status.state != STATE_MANIFEST) {
      return "the bootloader did not finish the download";
    }
    transport.sleepMs(pollDelay(status));
  }
  return "the bootloader did not finish the download";
}

bool dfuDetach(DfuTransport &transport, const DfuInterface &dfu) {
  return transport.out(REQUEST_DETACH, dfu.detachTimeoutMs, nullptr, 0);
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
