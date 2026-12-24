// Host test of DfuProtocol: ./test/run.sh

#include <stdio.h>
#include <string.h>
#include <vector>
#include "../lib/UsbCdcHost/src/DfuProtocol.h"
#include "FakeBootloader.h"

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

typedef std::vector<uint8_t> Image;

// A sketch as the bootloader judges it: its first word is a stack. No byte is 0xFF, so that a missing one is seen.
static Image makeImage(size_t size, uint8_t seed) {
  Image image(size);
  for (size_t i = 0; i < size; i++) image[i] = (uint8_t)((i * 7 + (i >> 8) + seed) % 255);
  const uint8_t start[4] = {0x00, 0x7F, 0x00, 0x20};
  memcpy(image.data(), start, 4);
  return image;
}

static DfuInterface dfu;
static size_t lastDone = 0;
static void progress(size_t done, size_t, void *) { lastDone = done; }

static const char *download(FakeBootloader &r4, const Image &image) {
  return dfuDownload(r4, dfu, image.data(), image.size(), progress, nullptr);
}

// The old sketch, in its bootloader (what 1200 baud does)
static FakeBootloader r4With(const Image &sketch) {
  FakeBootloader r4;
  r4.load(sketch);
  r4.restart(true);
  r4.sleepMs(700);
  return r4;
}

static void testDownload() {
  const Image old = makeImage(9000, 1);

  // Every size, a whole number of pages or not: written whole, each page once
  const size_t sizes[] = {1024, 2048, 2049, 4096, 7001, 175740, 0x3C000};
  for (size_t size : sizes) {
    const Image image = makeImage(size, 2);
    FakeBootloader r4 = r4With(old);
    CHECK(download(r4, image) == nullptr);
    CHECK(r4.holds(image) && !r4.programmedTwice && !r4.overflowed);
    CHECK(lastDone == (size + 2047) / 2048);
    CHECK(dfuDetach(r4, dfu) && !r4.inBootloader);   // the sketch starts
  }
  FakeBootloader r4 = r4With(old);
  CHECK(dfuDownload(r4, dfu, old.data(), 0x3C001, nullptr, nullptr) != nullptr && r4.holds(old));

  // A device left in error, or in the middle of a download, is cleared first
  for (uint8_t state : {10, 5}) {
    FakeBootloader dirty = r4With(old);
    dirty.state = state;
    CHECK(download(dirty, old) == nullptr && dirty.holds(old));
  }

  // An error, or a device that stays busy: reported, and no sketch starts
  FakeBootloader failing = r4With(old);
  failing.failAtBlock = 40;
  CHECK(download(failing, old) != nullptr && !failing.startsSketch());
  FakeBootloader stuck = r4With(old);
  stuck.neverEnds = true;
  CHECK(download(stuck, old) != nullptr);

  // A wrong poll time (24 bits: up to 4.6 hours) is waited 1 s at most, and the whole wait for a block ends
  FakeBootloader wrongPoll = r4With(old);
  wrongPoll.neverEnds = true;
  wrongPoll.pollMs = 0xFFFFFF;
  CHECK(download(wrongPoll, old) != nullptr && wrongPoll.now <= 10000);
}

// The machine switched off at every request of a write: the old sketch whole, or no sketch, or the new one whole. Never a mix.
static void testCutAtEveryRequest() {
  const Image old = makeImage(9000, 1);
  const Image image = makeImage(7001, 2);
  FakeBootloader whole = r4With(old);
  download(whole, image);

  for (long at = 0; at <= whole.requests; at++) {
    FakeBootloader r4 = r4With(old);
    r4.requestsLeft = at;
    const char *error = download(r4, image);
    CHECK((error == nullptr) == (at == whole.requests));
    CHECK(r4.holds(old) || !r4.startsSketch() || r4.holds(image));
  }
}

// The same at every step of the flash itself. What the bootloader does not allow to avoid: it programs the first page from its first
// word, so a cut DURING that very last page leaves a sketch that starts without its end.
static void testCutAtEveryFlashStep() {
  const Image old = makeImage(9000, 1);
  const Image image = makeImage(7001, 2);
  FakeBootloader whole = r4With(old);
  download(whole, image);

  const long lastPage = whole.flashSteps - 2048 / 8;
  for (long at = 0; at < whole.flashSteps; at++) {
    FakeBootloader r4 = r4With(old);
    r4.flashStepsLeft = at;
    CHECK(download(r4, image) != nullptr);
    const bool mixed = r4.startsSketch() && !r4.holds(old) && !r4.holds(image);
    CHECK(mixed == (at > lastPage));
  }
}

// ---------------------------------------------------------------- The whole update

static FakeR4 machineOn() {
  FakeR4 r4;
  r4.old = makeImage(9000, 1);
  r4.image = makeImage(7001, 2);
  r4.load(r4.old);
  r4.switchOn();
  return r4;
}

static bool update(FakeR4 &r4, int &tries, const char *version = "new") {
  r4.tries = &tries;
  const bool done = updateR4(r4, r4, dfu, {r4.image.data(), r4.image.size(), version}, tries, nullptr);
  CHECK(!r4.textTooLong && !r4.overflowed && !r4.programmedTwice);
  return done;
}

static bool says(const FakeR4 &r4, const char *text) { return strstr(r4.last, text) != nullptr; }

static void testUpdate() {
  FakeR4 r4 = machineOn();
  int tries = 0;
  CHECK(update(r4, tries) && r4.running() && r4.holds(r4.image));
  CHECK(tries == 1 && says(r4, "done"));

  // From the bootloader (a double tap), whatever an earlier write left in its buffer
  for (size_t blocks = 0; blocks < 32; blocks++) {
    FakeR4 tapped = machineOn();
    tapped.restart(true);
    tapped.sleepMs(700);
    for (size_t i = 0; i < blocks; i++) {
      uint8_t status[6];
      tapped.out(1, (uint16_t)(32 + i), tapped.old.data() + i * 64, 64);   // the start of a sketch: the worst content
      tapped.in(3, 0, status, 6);
      tapped.in(3, 0, status, 6);
    }
    CHECK(tapped.fill == blocks * 64);

    FakeR4 direct = tapped;
    if (blocks > 0) {   // the fault itself: without the restart, a write reported as good is shifted
      CHECK(download(direct, direct.image) == nullptr && !direct.holds(direct.image));
    }
    int used = 0;
    CHECK(update(tapped, used) && tapped.holds(tapped.image) && used == 1);
  }
}

// The update cut at every request, twice in a row, by the machine or by the bridge: what is left is safe, and the next try writes
// the exact image
static void testUpdateAfterCuts() {
  FakeR4 whole = machineOn();
  int tries = 0;
  update(whole, tries);

  for (bool cutsPower : {true, false}) {
    for (long first = 0; first < whole.requests; first++) {
      for (long second : {0L, 1L, 2L, 3L, 5L, 90L, first}) {
        FakeR4 r4 = machineOn();
        int used = 0;
        for (long at : {first, second}) {
          r4.cutsPower = cutsPower;
          r4.requestsLeft = at;
          CHECK(!update(r4, used));
          if (cutsPower) r4.switchOn();
          else r4.bridgeStarts();
          CHECK(r4.present() || r4.running());   // never a sketch that crashes: no double tap to do
        }
        CHECK(update(r4, used) && r4.running() && r4.holds(r4.image) && used == 3);
      }
    }
  }
}

static void testTries() {
  // An error in the bootloader: tried again at once, then dropped, the R4 in its bootloader
  FakeR4 failing = machineOn();
  failing.failAtBlock = 40;
  int tries = 0;
  CHECK(!update(failing, tries) && failing.present() && says(failing, "send the update again"));
  CHECK(failing.saved == std::vector<int>({1, 2, 3}));
  failing.failAtBlock = -1;   // sent again
  tries = 0;
  CHECK(update(failing, tries) && failing.holds(failing.image));

  // A bootloader that never opens: one try at each start of the machine, not for ever
  FakeR4 closed = machineOn();
  closed.bootloaderOpens = false;
  tries = 0;
  for (int start = 1; start <= 5; start++) {
    closed.switchOn();
    CHECK(!update(closed, tries) && tries == (start < 3 ? start : 3));
  }
  CHECK(closed.holds(closed.old));

  // Written, but the sketch never comes on the USB: not done
  FakeR4 mute = machineOn();
  mute.restart(true);
  mute.sleepMs(700);
  mute.mute = true;
  tries = 0;
  CHECK(!update(mute, tries) && tries == 1 && says(mute, "double tap"));

  // Written whole, but the restart is lost: it is asked again, the image is not written twice
  FakeR4 lost = machineOn();
  lost.detachesIgnored = 2;
  tries = 0;
  CHECK(update(lost, tries) && tries == 1 && lost.holds(lost.image));

  // Never restarted: the good sketch is left as it is, and the next power-up starts it
  FakeR4 stays = machineOn();
  stays.detachesIgnored = 1000;
  tries = 0;
  CHECK(!update(stays, tries) && tries == 3 && stays.present() && stays.holds(stays.image) && says(stays, "off and on"));
  stays.switchOn();
  CHECK(stays.running());

  // Any image is accepted: without a version, or with a firmware that does not answer, the R4 back on the USB is enough
  FakeR4 noVersion = machineOn();
  tries = 0;
  CHECK(update(noVersion, tries, UNKNOWN_VERSION) && tries == 1 && noVersion.holds(noVersion.image));
  FakeR4 silent = machineOn();
  silent.answers = false;
  tries = 0;
  CHECK(update(silent, tries) && tries == 1 && says(silent, "done"));

  // It answers another version: not done, and not for ever
  FakeR4 other = machineOn();
  tries = 0;
  for (int start = 1; start <= 3; start++) {
    CHECK(!update(other, tries, "another") && tries == start);
  }
  CHECK(says(other, "dropped"));
}

int main() {
  CHECK(findDfuInterface(BOOTLOADER, sizeof(BOOTLOADER), dfu));
  CHECK(dfu.interface == 0 && dfu.transferSize == 64 && dfu.detachTimeoutMs == 1000 && dfu.attributes == 7);
  DfuInterface two;
  CHECK(findDfuInterface(BOOTLOADER_TWO_ALTS, sizeof(BOOTLOADER_TWO_ALTS), two) && two.interface == 0 && two.transferSize == 64);
  CHECK(!findDfuInterface(SKETCH_RUNTIME, sizeof(SKETCH_RUNTIME), dfu));
  CHECK(!findDfuInterface(BOOTLOADER, 20, dfu));
  findDfuInterface(BOOTLOADER, sizeof(BOOTLOADER), dfu);

  testDownload();
  testCutAtEveryRequest();
  testCutAtEveryFlashStep();
  testUpdate();
  testUpdateAfterCuts();
  testTries();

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
