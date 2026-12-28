// LinkXiao.cpp: see LinkXiao.h

#include "LinkXiao.h"
#include <Arduino.h>
#include "../console/ConsoleEvents.h"
#include "../hw/platform/xiao_s3/UsbConsoleXiao.h"
#include "ConsoleTee.h"
#include "FilesXiao.h"
#include "HandOver.h"
#include "LogXiao.h"
#include "ProfilesXiao.h"
#include "ScaleXiao.h"
#include "WebXiao.h"

FlashGate flashGate;
LineMailbox lineMailbox;
ConsoleRing consoleRing;
MachineWord machineWord;
std::atomic<bool> restartWanted{false};
std::atomic<bool> curveLost{false};

// All in the PSRAM: the internal RAM is for the radio. The ring is larger than the longest answer (the journal and its curves, some 40 KB, 96 KB at most)
static const size_t RING_BYTES = 128 * 1024;   // (a power of two: its positions wrap around with a uint32_t)
static const size_t FAST_BYTES = 64 * 1024;    // the samples of one coffee, 120 s at most, about 40 bytes each

// Called at the end of the setup of the machine, in the main loop's task
void LinkXiao::begin() {
  logBegin();
  consoleRing.begin(static_cast<char *>(ps_malloc(RING_BYTES)), RING_BYTES);
  fastCurve.begin(static_cast<char *>(ps_malloc(FAST_BYTES)), static_cast<char *>(ps_malloc(FAST_BYTES)), FAST_BYTES);
  if (consoleRing.ready()) {
    static ConsoleTee tee(usbConsole(), consoleRing);
    consoleSetDestination(&tee);
  } else {
    logEvent("Memory: no PSRAM, the console and the journal do not answer by the network");
  }
  profilesTellLog();
  webBegin();   // the Wi-Fi first, then the scale: the order of the bridge (webBegin() starts it)
}

bool LinkXiao::takeBattery(uint8_t &percent) {
  return scaleTakeBattery(percent);
}

bool LinkXiao::takeWeight(float &grams) {
  return scaleTakeWeight(grams);
}

int LinkXiao::read(bool lineMayStart) {
  return lineMailbox.read(lineMayStart);
}

void LinkXiao::machineIs(const MachineNow &now) {
  flashGate.set(now.flashQuiet);
  machineWord.set(now);
}

bool LinkXiao::restartAsked() const {
  return restartWanted.load();
}

void LinkXiao::tareScale(bool) {
  scaleTare();
}

// The text the R4 prints, which the bridge gathers in the same buffers
static void keep(const char *line) {
  if (!fastCurve.add(line, strlen(line))) {
    curveLost.store(true);
  }
}

void LinkXiao::sample(const LiveSample &sample) {
  char line[SAMPLE_LINE_SIZE];
  sampleLine(line, sample);
  keep(line);
}

void LinkXiao::samplesOver(bool kept, uint8_t sequence, bool) {
  char line[12] = "S DROP";
  if (kept) {
    snprintf(line, sizeof(line), "S END %u", (unsigned)sequence);
  }
  keep(line);
}
