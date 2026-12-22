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

void StorageScheduler::saveSettingsNow() {
  settingsPending_ = false;
  store_.save(settings_);
}

void StorageScheduler::saveOpvPressure(float bar) {
  opvBar_ = bar;
  opvPending_ = true;
}

void StorageScheduler::run(uint32_t now, bool quiet) {
  if (!quiet) {
    return;
  }

  if (journal_.writePending()) {
    journal_.write();
  } else if (learning_.writePending()) {
    learning_.writeNext();
  } else if (opvPending_) {
    opvPending_ = false;
    store_.saveOpvPressure(opvBar_);
    char bar[12], line[48];
    formatFixed(bar, sizeof(bar), store_.loadOpvPressure(), 2);   // what the flash holds now
    snprintf(line, sizeof(line), "CAL OPV stored: %s bar", bar);
    consoleStart(true);
    consolePrintln((const char *)line);
  } else if (settingsPending_ && (uint32_t)(now - settingsChangedAt_) >= SETTINGS_SAVE_DELAY_MS) {
    settingsPending_ = false;
    store_.save(settings_);
  } else if (journal_.curvePending()) {
    journal_.stepCurve();
  } else if (journal_.takeChanged()) {   // the line and its curve are in the flash: whoever keeps a copy reads them now
    consoleStart(true);
    consolePrintln("NEWSHOT");
  } else if (bootLogPending() && now >= BOOT_LOG_WRITE_DELAY_MS) {
    bootLogWrite();   // the cause of this start, once the board has run a while (BootLog.h)
  }
}
