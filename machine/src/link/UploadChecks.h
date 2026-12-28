/*
  UploadChecks: is the file received the right one? Looked at while it comes, before anything of it is used (GuardedUpload.h).

  The firmware: an image of an ESP32-S3 that says it is this machine. The board verifies the image itself (its hash), but the firmware of the bridge is a
  valid image too, for the same board: written here by mistake, there would be no machine left and nothing to drive the outputs. So the image
  holds the text COFFEE_BOARD=<board>, ended by a zero, beside COFFEE_VERSION=<version> (Version.h).

  Pure logic, tested on the PC (test/test_link_upload.cpp).
*/

#pragma once
#include <string.h>
#include "GuardedUpload.h"

// Finds "<name>=<value>" ended by a zero in a flow of bytes cut anywhere. An empty or strange value is not one: the names themselves are texts of the image
class TagReader {
  public:
    // The first letter of the name must not come again in it: a search that fails starts again at the byte it failed on
    explicit TagReader(const char *name) : name_(name), nameLength_(strlen(name)) {}

    void reset() {
      matched_ = 0;
      length_ = 0;
      found_ = false;
    }

    void add(const uint8_t *data, size_t length) {
      for (size_t i = 0; i < length && !found_; i++) {
        const char c = (char)data[i];
        if (matched_ < nameLength_) {
          matched_ = c == name_[matched_] ? matched_ + 1 : c == name_[0] ? 1 : 0;
          length_ = 0;
        } else if (c == '\0' && length_ > 0) {
          value_[length_] = '\0';
          found_ = true;
        } else if (allowed(c) && length_ < sizeof(value_) - 1) {
          value_[length_++] = c;
        } else {
          matched_ = c == name_[0] ? 1 : 0;
        }
      }
    }

    const char *value() const { return found_ ? value_ : ""; }

  private:
    static bool allowed(char c) {
      return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || (c != '\0' && strchr(" .:+_-", c) != nullptr);
    }

    const char *name_;
    size_t nameLength_;
    size_t matched_ = 0;
    size_t length_ = 0;
    bool found_ = false;
    char value_[48] = "";   // that of a version (Version.h)
};

class FirmwareCheck : public UploadCheck {
  public:
    explicit FirmwareCheck(const char *board) : board_(board) {}

    void reset() override {
      boardTag_.reset();
      versionTag_.reset();
    }

    const char *look(size_t offset, const uint8_t *data, size_t length) override {
      if (!byteIs(0, 0xE9, offset, data, length)) {
        return "not a firmware of an ESP32";
      }
      if (!byteIs(12, CHIP_ESP32S3, offset, data, length) || !byteIs(13, 0, offset, data, length)) {
        return "a firmware for another chip";
      }
      boardTag_.add(data, length);
      versionTag_.add(data, length);
      return nullptr;
    }

    const char *whole() override { return strcmp(boardTag_.value(), board_) == 0 ? nullptr : "not the firmware of this machine"; }

    const char *version() const { return versionTag_.value()[0] != '\0' ? versionTag_.value() : "unknown"; }

  private:
    static const uint8_t CHIP_ESP32S3 = 9;   // esp_chip_id_t, bytes 12 and 13 of the header of an image

    // The byte at that place of the file, if it is in this piece
    static bool byteIs(size_t place, uint8_t wanted, size_t offset, const uint8_t *data, size_t length) {
      return place < offset || place >= offset + length || data[place - offset] == wanted;
    }

    const char *board_;
    TagReader boardTag_{"COFFEE_BOARD="};
    TagReader versionTag_{"COFFEE_VERSION="};
};

// The phone app: an APK is a zip. Android itself checks its signature before it installs it
class AppCheck : public UploadCheck {
  public:
    void reset() override {}
    const char *look(size_t offset, const uint8_t *data, size_t length) override {
      for (size_t i = offset; i < 2 && i - offset < length; i++) {
        if (data[i - offset] != (uint8_t)"PK"[i]) {
          return "not an APK";
        }
      }
      return nullptr;
    }
    const char *whole() override { return nullptr; }
};
