// FlashMediumXiao.cpp: see FlashMedium.h (ESP-IDF 4.4, Arduino core 2.0.17). NOT TRIED ON A BOARD YET.
#include "../ConsoleOut.h"
#include "FlashMedium.h"
#include <LittleFS.h>
#include <esp_partition.h>
#include <nvs.h>
#include <nvs_flash.h>

static const char *const PARTITION = "machine";    // partitions_xiao_s3.csv
static const char *const NAMESPACE = "machine";

// At the start, so a computer that opens the port later does not see it
static void say(const char *line) {
  consoleStart(true);
  consolePrintln(line);
}

class XiaoFlash : public FlashMedium {
  public:
    void begin() override {
      valuesReady_ = beginValues();
      if (!valuesReady_) {
        say("ERR flash: NVS not usable, the settings are not kept");
      }
      filesReady_ = beginFiles();
      if (!filesReady_) {
        problem_ = "the file system cannot be used";
        say("ERR flash: LittleFS not usable, the journal is not kept");
      }
    }

    size_t readValue(const char *name, void *data, size_t size) override {
      size_t stored = 0;
      if (!valuesReady_ || nvs_get_blob(values_, name, nullptr, &stored) != ESP_OK) {
        return 0;
      }
      if (stored <= size && nvs_get_blob(values_, name, data, &stored) != ESP_OK) {
        return 0;
      }
      return stored;
    }

    bool writeValue(const char *name, const void *data, size_t size) override {
      return valuesReady_ && nvs_set_blob(values_, name, data, size) == ESP_OK && nvs_commit(values_) == ESP_OK;
    }

    size_t readFile(const char *name, void *data, size_t size) override {
      File file = filesReady_ ? LittleFS.open(name, "r") : File();
      if (!file) {
        return 0;
      }
      const size_t stored = file.size();
      const bool read = stored > size || file.read(static_cast<uint8_t *>(data), stored) == stored;
      file.close();
      return read ? stored : 0;
    }

    bool writeFile(const char *name, const void *data, size_t size) override { return put(name, "w", data, size); }
    bool appendFile(const char *name, const void *data, size_t size) override { return put(name, "a", data, size); }

    bool renameFile(const char *from, const char *to) override { return filesReady_ && LittleFS.rename(from, to); }

    void removeFile(const char *name) override {
      if (filesReady_ && LittleFS.exists(name)) {
        LittleFS.remove(name);
      }
    }

    bool fileExists(const char *name) override { return filesReady_ && LittleFS.exists(name); }
    const char *filesProblem() const override { return problem_; }

  private:
    bool put(const char *name, const char *mode, const void *data, size_t size) {
      File file = filesReady_ ? LittleFS.open(name, mode) : File();
      if (!file) {
        return false;
      }
      const bool written = file.write(static_cast<const uint8_t *>(data), size) == size;
      file.close();
      return written;
    }

    // The partition is erased in these two cases only: NVS cannot be used otherwise (no page left, or written by a newer version of it). Any
    // other failure leaves what it holds alone.
    bool beginValues() {
      esp_err_t error = nvs_flash_init_partition(PARTITION);
      if (error == ESP_ERR_NVS_NO_FREE_PAGES || error == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        say("ERR flash: NVS erased, the settings and the learned values take their defaults");
        error = nvs_flash_erase_partition(PARTITION);
        if (error == ESP_OK) {
          error = nvs_flash_init_partition(PARTITION);
        }
      }
      return error == ESP_OK && nvs_open_from_partition(PARTITION, NAMESPACE, NVS_READWRITE, &values_) == ESP_OK;
    }

    // The partition was never written: the first start of a board
    static bool filesBlank() {
      const esp_partition_t *partition = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, nullptr);
      uint8_t bytes[64];
      if (partition == nullptr || esp_partition_read(partition, 0, bytes, sizeof(bytes)) != ESP_OK) {
        return false;
      }
      for (uint8_t byte : bytes) {
        if (byte != 0xFF) {
          return false;
        }
      }
      return true;
    }

    // Formatted only if it cannot be mounted: the first start of a board, or a file system that is damaged. The second one loses the journal and the profiles: not
    // for one failure, which may be of the supply that has just come.
    bool beginFiles() {
      if (LittleFS.begin(false)) {
        return true;
      }
      const bool blank = filesBlank();
      for (int tries = 1; !blank && tries < MOUNT_TRIES; tries++) {
        delay(MOUNT_PAUSE_MS);
        if (LittleFS.begin(false)) {
          return true;
        }
      }
      problem_ = blank ? "the file system was formatted at this start (it was blank)" : "the file system was formatted at this start (it could not be mounted)";
      say("FLASH LittleFS formatted, the journal starts empty");   // (no ERR: it is so at the first start of a board)
      return LittleFS.begin(true);
    }

    static const int MOUNT_TRIES = 3;
    static const uint32_t MOUNT_PAUSE_MS = 100;

    nvs_handle_t values_ = 0;
    bool valuesReady_ = false;
    bool filesReady_ = false;
    const char *problem_ = "";
};

FlashMedium &flashMedium() {
  static XiaoFlash flash;
  return flash;
}
