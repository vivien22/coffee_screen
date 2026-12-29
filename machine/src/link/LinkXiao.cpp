// LinkXiao.cpp: see LinkXiao.h

#include "LinkXiao.h"
#include <Arduino.h>
#include "../core/storage/Journal.h"
#include "../hw/platform/xiao_s3/UsbConsoleXiao.h"
#include "ConsoleTee.h"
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

// In the PSRAM: the internal RAM is for the radio. The ring is larger than the longest answer (the journal and its 50 curves: some 100 KB, 260 KB at most)
static const size_t RING_BYTES = 512 * 1024;   // (a power of two: its positions wrap around with a uint32_t)

// Called at the end of the setup of the machine, in the main loop's task
void LinkXiao::begin() {
  logBegin();
  consoleRing.begin(static_cast<char *>(ps_malloc(RING_BYTES)), RING_BYTES);
  if (consoleRing.ready()) {
    static ConsoleTee tee(usbConsole(), consoleRing);
    consoleSetDestination(&tee);
  } else {
    logEvent("Memory: no PSRAM, the console and the journal do not answer by the network");
  }
  profilesTellLog();
  journalTellLines();   // for the curves the web server is asked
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
