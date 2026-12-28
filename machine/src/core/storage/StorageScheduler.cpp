// StorageScheduler.cpp: see StorageScheduler.h

#include "StorageScheduler.h"

#include "../../common/config/Config.h"
#include "../../hw/platform/ConsoleOut.h"
#include "../../hw/platform/FormatFixed.h"
#include "BootLog.h"

void StorageScheduler::saveSettings() {
  settingsPending_ = true;
  settingsChangedAt_ = millis();
}

bool StorageScheduler::saveSettingsNow() {
  settingsPending_ = !store_.save(settings_);   // not written: they wait again, for run() (the extraction that starts does not wait)
  settingsChangedAt_ = millis();           // whoever sets them pending stamps them: run() reads a stamp older than 24.8 days as ahead
  return !settingsPending_;
}

void StorageScheduler::saveOpvPressure(float bar) {
  opvBar_ = bar;
  opvPending_ = true;
}

void StorageScheduler::run(uint32_t now, bool quiet) {
  if (quiet) {
    step(now, false);
  }
}

bool StorageScheduler::step(uint32_t now, bool atOnce) {
  if (retryWait_ && (uint32_t)(now - failedAt_) < FLASH_RETRY_MS) {
    return true;   // a block could not be written a moment ago: what waits is asked again later, not in every pass
  }
  retryWait_ = false;
  bool written = true;   // what this pass has to write, if anything, is in the flash

  if (journal_.writePending()) {
    written = journal_.write();
  } else if (learning_.writePending()) {
    written = learning_.writeNext();
  } else if (opvPending_) {
    opvPending_ = false;
    written = store_.saveOpvPressure(opvBar_);
    const bool stored = written && store_.holdsOpvPressure(opvBar_);   // (refused: said, not tried again, the user has the value on the console)
    char bar[12], line[72];
    formatFixed(bar, sizeof(bar), opvBar_, 2);
    snprintf(line, sizeof(line), stored ? "CAL OPV stored: %s bar" : "ERR CAL OPV not stored: the EEPROM did not take %s bar", bar);
    consoleStart(true);
    consolePrintln((const char *)line);
  } else if (settingsPending_ && (atOnce || (int32_t)(now - settingsChangedAt_) >= (int32_t)SETTINGS_SAVE_DELAY_MS)) {
    // (signed: a change made in this very pass can be a millisecond later than its `now`)
    written = store_.save(settings_);
    settingsPending_ = !written;
  } else if (journal_.curvePending()) {
    written = journal_.stepCurve();
  } else if (journal_.takeChanged()) {   // the line and its curve are in the flash: whoever keeps a copy reads them now
    journal_.tellSamplesOver(true);
    events_.journalChanged();
  } else if (bootLogPending() && (atOnce || now >= BOOT_LOG_WRITE_DELAY_MS)) {
    written = bootLogWrite();   // the cause of this start, once the board has run a while (BootLog.h)
  } else {
    return false;
  }

  // Each owner kept what it could not write (it is still pending): the next try comes FLASH_RETRY_MS later
  if (!written) {
    retryWait_ = true;
    failedAt_ = now;
  }
  return true;
}
