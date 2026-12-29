// UpdatesXiao.cpp: see UpdatesXiao.h

#include "UpdatesXiao.h"
#include <LittleFS.h>
#include <MD5Builder.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include "../hw/platform/xiao_s3/FileLock.h"
#include "FileRoom.h"
#include "LogXiao.h"
#include "UploadChecks.h"

// ---------------------------------------------------------------- The firmware

// In every image of this board (UploadChecks.h); the check compares with this very text, which keeps it in the image
static const char BOARD_TAG[] = "COFFEE_BOARD=xiao_s3";

static bool waits = false;

class FirmwareTarget : public UploadTarget {
  public:
    const char *open(size_t &room) override {
      if (waits) {
        return "a new firmware waits for the restart";
      }
      partition_ = esp_ota_get_next_update_partition(nullptr);
      // (sequential writes: each sector is erased when the image reaches it, not the whole place at once)
      if (partition_ == nullptr || esp_ota_begin(partition_, OTA_WITH_SEQUENTIAL_WRITES, &handle_) != ESP_OK) {
        return "no place for a firmware";
      }
      opened_ = true;
      room = partition_->size;
      return nullptr;
    }

    bool write(const uint8_t *data, size_t length) override { return esp_ota_write(handle_, data, length) == ESP_OK; }

    const char *close(size_t) override {
      opened_ = false;   // (esp_ota_end() frees the handle whatever it answers)
      return esp_ota_end(handle_) == ESP_OK ? nullptr : "the image is damaged";
    }

    // Nothing is written yet (select()): a coffee may start right after the gate was looked at
    const char *keep() override {
      waits = true;
      return nullptr;
    }

    // It is the one of the next start: the whole image is read and verified again, then the choice is written
    void select() {
      if (waits && esp_ota_set_boot_partition(partition_) != ESP_OK) {
        logEvent("Firmware: the new image is refused, the old one starts again");
      }
    }

    void drop() override {
      if (opened_) {
        esp_ota_abort(handle_);   // frees its memory, writes nothing
        opened_ = false;
      }
    }

  private:
    const esp_partition_t *partition_ = nullptr;
    esp_ota_handle_t handle_ = 0;
    bool opened_ = false;
};

static FirmwareTarget firmwareTarget;
static FirmwareCheck firmwareCheck(BOARD_TAG + sizeof("COFFEE_BOARD=") - 1);
GuardedUpload firmwareUpload(flashGate, firmwareTarget, firmwareCheck);

// The control restarts the board at rest only (MachineControl::updateStorage()), its writes done: the one moment when nothing can be delayed. A power cut before
// it keeps the old firmware, and the new one is to be sent again. (A crash does not come here.)
static void beforeRestart() {
  firmwareTarget.select();
}

bool firmwareWaits() {
  return waits;
}

const char *uploadedVersion() {
  return firmwareCheck.version();
}

// ---------------------------------------------------------------- The phone app

// One APK, as on the bridge: the old one goes before the new one is written (two are never needed). The MD5 is written last and removed first: an APK without it
// is never offered.
const char *const APP_FILE = "/app.apk";
static const char *const APP_MD5_FILE = "/app.md5";

// Each operation on a file has its own turn (FileLock.h), then looks at the gate: a coffee may have started during the wait
static void restForFiles() { delay(1); }

static char keptMd5[33] = "";
static File appFile;
static bool appLeftover = false;   // files to remove, as soon as the gate allows it

// true: nothing is left of any app. false: the gate has closed meanwhile, the rest is for later
static bool forgetApp() {
  keptMd5[0] = '\0';
  appLeftover = true;
  if (appFile) {
    const FileTurn turn(restForFiles);
    if (!flashGate.open()) {
      return false;
    }
    appFile.close();   // (it writes its last bytes: not done when the upload is dropped)
  }
  for (const char *name : {APP_MD5_FILE, APP_FILE}) {
    const FileTurn turn(restForFiles);
    if (!flashGate.open()) {
      return false;
    }
    if (LittleFS.exists(name)) {
      LittleFS.remove(name);
    }
  }
  appLeftover = false;
  return true;
}

class AppTarget : public UploadTarget {
  public:
    const char *open(size_t &room) override {
      static const char *const FAILED = "the flash could not be written";
      if (!forgetApp()) {
        return FAILED;
      }
      {
        const FileTurn turn(restForFiles);
        if (!flashGate.open()) {
          return FAILED;
        }
        room = appRoom(LittleFS.totalBytes(), LittleFS.usedBytes());   // (the room of the journal and of the profiles is not in it)
      }
      const FileTurn turn(restForFiles);
      if (!flashGate.open()) {
        return FAILED;
      }
      appFile = LittleFS.open(APP_FILE, "w");
      digest_.begin();
      return appFile ? nullptr : FAILED;
    }

    bool write(const uint8_t *data, size_t length) override {
      digest_.add(const_cast<uint8_t *>(data), length);
      const FileTurn turn(restForFiles);
      return flashGate.open() && appFile.write(data, length) == length;
    }

    const char *close(size_t length) override {
      const FileTurn turn(restForFiles);
      if (!flashGate.open()) {
        return "the flash could not be written";   // (forgetApp() closes it)
      }
      appFile.close();
      // The last bytes are only written by close(), which tells no error: the size kept does
      File kept = LittleFS.open(APP_FILE, "r");
      const bool whole = kept && kept.size() == length;
      kept.close();
      return whole ? nullptr : "it could not be written whole";
    }

    const char *keep() override {
      digest_.calculate();
      const String md5 = digest_.toString();
      const FileTurn turn(restForFiles);
      if (!flashGate.open()) {
        return "the flash could not be written";
      }
      File file = LittleFS.open(APP_MD5_FILE, "w");
      const bool written = file && file.print(md5) == md5.length();
      file.close();
      if (!written) {
        return "the flash could not be written";
      }
      strlcpy(keptMd5, md5.c_str(), sizeof(keptMd5));
      return nullptr;
    }

    void drop() override {
      keptMd5[0] = '\0';
      appLeftover = true;   // updatesUpdate() removes it
    }

  private:
    MD5Builder digest_;
};

static AppTarget appTarget;
static AppCheck appCheck;
GuardedUpload appUpload(flashGate, appTarget, appCheck);

const char *appMd5() {
  return keptMd5;
}

void updatesBegin() {
  esp_register_shutdown_handler(beforeRestart);
  const FileTurn turn(restForFiles);
  File file = LittleFS.exists(APP_MD5_FILE) ? LittleFS.open(APP_MD5_FILE, "r") : File();
  char md5[sizeof(keptMd5)] = "";
  const size_t length = file ? file.read(reinterpret_cast<uint8_t *>(md5), sizeof(md5)) : 0;   // (not readString...(): it waits 1 s at the end of a file, with the turn)
  file.close();
  if (length == sizeof(keptMd5) - 1 && LittleFS.exists(APP_FILE)) {
    memcpy(keptMd5, md5, length);
  } else {
    appLeftover = true;   // an upload cut by a restart
  }
}

void updatesUpdate() {
  if (appLeftover && flashGate.open()) {
    forgetApp();
  }
}
