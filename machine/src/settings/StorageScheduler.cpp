// StorageScheduler.cpp: see StorageScheduler.h

#include "StorageScheduler.h"

#include "../Config.h"
#include "../platform/ConsoleOut.h"
#include "BootLog.h"

void StorageScheduler::saveSettings(const Settings &settings) {
  pendingSettings_ = settings;
  settingsPending_ = true;
  settingsChangedAt_ = millis();
}

void StorageScheduler::saveSettingsNow(const Settings &settings) {
  settingsPending_ = false;
  store_.save(settings);
}

void StorageScheduler::run(uint32_t now, bool quiet) {
  if (!quiet) {
    return;
  }

  if (journal_.writePending()) {
    journal_.write();
  } else if (learning_.writePending()) {
    learning_.writeNext();
  } else if (settingsPending_ && (uint32_t)(now - settingsChangedAt_) >= SETTINGS_SAVE_DELAY_MS) {
    settingsPending_ = false;
    store_.save(pendingSettings_);
  } else if (journal_.curvePending()) {
    journal_.stepCurve();
  } else if (journal_.takeChanged()) {   // the line and its curve are in the flash: whoever keeps a copy reads them now
    consoleStart(true);
    consolePrintln("NEWSHOT");
  } else if (bootLogPending() && now >= BOOT_LOG_WRITE_DELAY_MS) {
    bootLogWrite();   // the cause of this start, once the board has run a while (BootLog.h)
  }
}
