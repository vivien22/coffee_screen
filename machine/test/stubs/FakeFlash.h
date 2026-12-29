// FakeFlash: the flash of the ESP32-S3 (platform/xiao_s3/FlashMedium.h) for the tests. It holds the values and the files, refuses a write, and loses its power in
// the middle of any of its operations. What the real NVS and LittleFS do is assumed here, not proven: the board has to.
// A program includes it once: it DEFINES flashMedium(), and the date (wallClock()).
#pragma once
#include <functional>
#include <map>
#include <set>
#include <string.h>
#include <string>
#include <vector>
#include "src/hw/platform/xiao_s3/FileLock.h"
#include "src/hw/platform/xiao_s3/FlashMedium.h"
#include "src/hw/platform/xiao_s3/WallClock.h"

typedef std::vector<uint8_t> Bytes;
struct PowerCut {};

// How the next write is refused
enum Refusal {
  NONE,
  WRITE_REFUSED,       // the medium says no, nothing is stored
  STORED_BUT_REFUSED,  // the medium says no, although the bytes are there (NVS: set, then a commit that fails)
  FILE_CUT_SHORT,      // LittleFS says yes, and the end of the file is missing: the close tells no error
  RENAME_REFUSED
};

class FakeFlash : public FlashMedium {
  public:
    std::map<std::string, Bytes> values, files;
    bool valuesMount = true, filesMount = true;
    std::set<std::string> unreadable;       // files that are there and give nothing
    std::string problem;                    // what the start says of the files
    Refusal refusal = NONE;                 // of the next write, once
    bool setIsStored = false;               // NVS between the set and the commit: the new value may be there already, or not
    std::vector<std::string> written;       // the names, in the order of the writes (a file: the one renamed)

    // The power is lost at the operation number `cutAt` (from 0) after this call; -1: never
    void cutAfter(int operations) { cutAt_ = operations; operations_ = 0; }
    int operations() const { return operations_; }

    std::function<void()> duringRead;        // what the other core does in the middle of the next reading of a file, once

    int withoutTurn = 0;                     // the operations on a file by someone who had not taken the FileLock

    size_t room = (size_t)-1;                // bytes left for the files: one that does not fit is cut, and the medium says so

    void begin() override { valuesReady_ = valuesMount; filesReady_ = filesMount; }

    size_t readValue(const char *name, void *data, size_t size) override { return valuesReady_ ? read(values, name, data, size) : 0; }
    size_t readFile(const char *name, void *data, size_t size) override {
      onFile();
      const size_t stored = filesReady_ && !unreadable.count(name) ? read(files, name, data, size) : 0;
      if (stored > 0 && duringRead) {
        const std::function<void()> meanwhile = duringRead;
        duringRead = nullptr;
        meanwhile();
        memset((uint8_t *)data + size_t(stored / 2), 0xEE, (stored < size ? stored : size) - stored / 2);   // its blocks now hold something else
      }
      return stored;
    }
    bool fileExists(const char *name) override { onFile(); return filesReady_ && files.count(name); }
    const char *filesProblem() const override { return problem.c_str(); }

    bool writeValue(const char *name, const void *data, size_t size) override {
      if (!valuesReady_ || take(WRITE_REFUSED)) {
        return false;
      }
      const Bytes bytes((const uint8_t *)data, (const uint8_t *)data + size);
      operation();   // nothing written yet
      if (setIsStored) {
        values[name] = bytes;
      }
      operation();   // set, not committed
      values[name] = bytes;
      operation();   // committed, the caller does not know it
      if (take(STORED_BUT_REFUSED)) {
        return false;
      }
      written.push_back(name);
      return true;
    }

    bool writeFile(const char *name, const void *data, size_t size) override {
      onFile();
      if (!filesReady_ || take(WRITE_REFUSED)) {
        return false;
      }
      const uint8_t *bytes = (const uint8_t *)data;
      operation();
      files[name] = Bytes();   // opened: whatever it held is gone
      operation();
      files[name] = Bytes(bytes, bytes + size / 2);
      operation();
      files[name] = Bytes(bytes, bytes + size - 1);
      operation();
      if (take(FILE_CUT_SHORT)) {
        return true;
      }
      if (size > room) {
        return false;
      }
      room -= size;
      files[name] = Bytes(bytes, bytes + size);   // closed
      operation();
      return true;
    }

    bool appendFile(const char *name, const void *data, size_t size) override {
      onFile();
      if (!filesReady_ || take(WRITE_REFUSED)) {
        return false;
      }
      const uint8_t *bytes = (const uint8_t *)data;
      operation();
      const size_t taken = take(FILE_CUT_SHORT) ? size - 1 : size;
      for (size_t part : {taken / 2, taken - taken / 2}) {
        if (part > room) {
          return false;
        }
        room -= part;
        files[name].insert(files[name].end(), bytes, bytes + part);
        bytes += part;
        operation();
      }
      return true;
    }

    bool renameFile(const char *from, const char *to) override {
      onFile();
      if (!filesReady_ || !files.count(from) || take(RENAME_REFUSED)) {
        return false;
      }
      operation();
      files[to] = files[from];
      files.erase(from);
      operation();
      written.push_back(to);
      return true;
    }

    void removeFile(const char *name) override {
      onFile();
      if (filesReady_ && files.count(name)) {
        operation();
        files.erase(name);
        operation();
      }
    }

  private:
    void onFile() { withoutTurn += !fileLock().taken(); }

    static size_t read(const std::map<std::string, Bytes> &from, const char *name, void *data, size_t size) {
      const auto found = from.find(name);
      if (found == from.end()) {
        return 0;
      }
      memcpy(data, found->second.data(), size < found->second.size() ? size : found->second.size());
      return found->second.size();
    }

    bool take(Refusal kind) {
      const bool now = refusal == kind;
      if (now) {
        refusal = NONE;
      }
      return now;
    }

    void operation() {
      if (operations_++ == cutAt_) {
        throw PowerCut();
      }
    }

    bool valuesReady_ = false, filesReady_ = false;
    int cutAt_ = -1, operations_ = 0;
};
static FakeFlash fake;
FlashMedium &flashMedium() { return fake; }

static uint32_t stubDate = 0;   // no network
uint32_t wallClock() { return stubDate; }
