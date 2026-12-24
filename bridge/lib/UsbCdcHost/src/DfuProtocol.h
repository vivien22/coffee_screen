// The firmware download of USB DFU 1.1, in the order that suits the bootloader of the Nano R4. Used by the bridge to update the R4.
// Pure C++ (no Arduino, no ESP-IDF): tested on the PC by test/test_dfu.cpp against a simulation of that bootloader, whose rules are
// at the top of test/FakeBootloader.h.

#pragma once
#include <stddef.h>
#include <stdint.h>

struct DfuInterface {
  uint8_t interface = 0;
  uint8_t attributes = 0;
  uint16_t detachTimeoutMs = 0;
  uint16_t transferSize = 0;     // the size of each block: block n belongs at n * transferSize
};

// The DFU interface of the bootloader (protocol 2, "DFU mode"; the sketch only has a runtime one, protocol 1) and its functional
// descriptor. False if there is none or if the descriptor is broken.
bool findDfuInterface(const uint8_t *descriptor, size_t length, DfuInterface &found);

// The control requests to the DFU interface (the index is the interface): class requests, out to or in from the device
class DfuTransport {
  public:
    virtual ~DfuTransport() {}
    virtual bool out(uint8_t request, uint16_t value, const uint8_t *data, uint16_t length) = 0;
    virtual bool in(uint8_t request, uint16_t value, uint8_t *data, uint16_t length) = 0;
    virtual void sleepMs(uint32_t ms) = 0;
    // The bootloader is there (on the bus, open)
    virtual bool present() = 0;
};

// done and total in pages
typedef void (*DfuProgress)(size_t done, size_t total, void *context);

// Writes the image. nullptr when done, otherwise what failed. A write that fails or is cut leaves no sketch that starts: the R4 stays
// in its bootloader. The bootloader must be freshly started (dfuRestartBootloader). The DETACH that starts the
// new firmware is up to the caller.
const char *dfuDownload(DfuTransport &transport, const DfuInterface &dfu, const uint8_t *image, size_t size, DfuProgress progress,
                        void *context);

// The DETACH request: the bootloader of the R4 starts the sketch
bool dfuDetach(DfuTransport &transport, const DfuInterface &dfu);

// Erases the start of the sketch and restarts the bootloader. Only a restart empties the buffer where it gathers the blocks: after a
// write that stopped half way, the next one would be shifted, and reported as good.
const char *dfuRestartBootloader(DfuTransport &transport, const DfuInterface &dfu);

// The R4 outside its bootloader, and what the update tells
class R4Link {
  public:
    virtual ~R4Link() {}
    virtual bool running() = 0;              // its sketch is on the USB
    virtual bool rebootToBootloader() = 0;
    virtual void askVersion() = 0;           // the answer comes later in version()
    virtual const char *version() = 0;       // UNKNOWN_VERSION until then
    virtual void saveTries() = 0;            // the count of tries has just changed
    virtual void say(const char *text) = 0;  // for the page: 160 characters with the zero
};

struct R4Image {
  const uint8_t *data;
  size_t size;
  const char *version;   // UNKNOWN_VERSION: not compared
};

static const int R4_UPDATE_TRIES = 3;

// Writes the image, again at once while the R4 waits in its bootloader, R4_UPDATE_TRIES tries in all (tries: those already used).
// True once the R4 is back on the USB with its new sketch, unless it answers another version than the one of the image. A sketch
// written whole that the bootloader does not start is never written again: it ends there, all the tries used. dfu is read after the bootloader came: it may change until then.
bool updateR4(R4Link &r4, DfuTransport &transport, const DfuInterface &dfu, const R4Image &image, int &tries, DfuProgress progress);

// A sketch for the Nano R4 (RA4M1): placed at 0x4000 after its bootloader, its stack in the 32 KB of RAM. nullptr if it looks right,
// otherwise why not: a wrong file is refused before the bootloader erases anything.
const char *checkR4Image(const uint8_t *image, size_t size);

// The version of a coffee_screen firmware. The sketch holds the text "COFFEE_VERSION=<version>" ended by a zero, and its console
// answers the command v with the line "VERSION <version>". A version is 1 to VERSION_SIZE - 1 characters among letters, digits and
// " .:+_-" (no quote: it goes into the JSON of /state as it is).
static const size_t VERSION_SIZE = 48;
static const char *const UNKNOWN_VERSION = "unknown";   // of an image that holds none, of an R4 that answers none

// The version written in an image: false if it has none (a firmware older than the versions) or a wrong one
bool findImageVersion(const uint8_t *image, size_t size, char *version, size_t versionSize);

// The version in a line of the R4 (without its end of line): false if the line is not "VERSION <version>"
bool parseVersionLine(const char *line, size_t length, char *version, size_t versionSize);
