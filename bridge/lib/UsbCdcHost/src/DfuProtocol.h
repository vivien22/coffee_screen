// The firmware download of USB DFU 1.1, as dfu-util does it (dfu-util -a 0 -D firmware.bin, then a DETACH: the "-Q" of the Arduino
// tools). Used by the bridge to update the Nano R4 from its bootloader. Pure C++ (no Arduino, no ESP-IDF): tested on the PC by
// test/test_dfu.cpp against a fake device.

#pragma once
#include <stddef.h>
#include <stdint.h>

struct DfuInterface {
  uint8_t interface = 0;
  uint8_t attributes = 0;        // bit 2: manifestation tolerant (back to idle after the download)
  uint16_t detachTimeoutMs = 0;
  uint16_t transferSize = 0;     // the size of each block: the device places block n at n * transferSize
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
    // The device is still there (on the bus). A device that resets once its image is kept goes away after the last block.
    virtual bool present() { return true; }
};

// done = bytes written so far
typedef void (*DfuProgress)(size_t done, size_t total, void *context);

// Writes the image block after block, then ends the download (manifestation). nullptr when done, otherwise what failed.
// The DETACH that starts the new firmware is up to the caller (the device may reset at once).
const char *dfuDownload(DfuTransport &transport, const DfuInterface &dfu, const uint8_t *image, size_t size, DfuProgress progress,
                        void *context);

// The DETACH request: the bootloader of the R4 starts the sketch
bool dfuDetach(DfuTransport &transport, const DfuInterface &dfu);

// A sketch for the Nano R4 (RA4M1): placed at 0x4000 after its bootloader, its stack in the 32 KB of RAM. nullptr if it looks right,
// otherwise why not: a wrong file is refused before the bootloader erases anything.
const char *checkR4Image(const uint8_t *image, size_t size);

// The version of a coffee_screen firmware. The sketch holds the text "COFFEE_VERSION=<version>" ended by a zero, and its console
// answers the command v with the line "VERSION <version>". A version is 1 to VERSION_SIZE - 1 characters among letters, digits and
// " .:+_-" (no quote: it goes into the JSON of /state as it is).
static const size_t VERSION_SIZE = 48;

// The version written in an image: false if it has none (a firmware older than the versions) or a wrong one
bool findImageVersion(const uint8_t *image, size_t size, char *version, size_t versionSize);

// The version in a line of the R4 (without its end of line): false if the line is not "VERSION <version>"
bool parseVersionLine(const char *line, size_t length, char *version, size_t versionSize);
