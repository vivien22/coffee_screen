/*
  FlashMedium: the two places of the flash of the ESP32-S3 where storage/FlashXiao.cpp keeps its zones, as few calls as it needs. It knows neither
  what they hold nor the order of the writes. FlashMediumXiao.cpp is the real one; test/test_xiao_flash.cpp has one that loses its power.

  A VALUE is in NVS, the partition "machine" (partitions_xiao_s3.csv): replaced at once, a power cut leaves the old one or the new one, and
  NVS checks it by itself (a CRC). A FILE is in LittleFS: a power cut while it is written can leave a part of it, and nobody checks what it holds;
  only the change of its name is done at once.

  A medium that could not be made ready holds nothing and refuses every write.
*/

#pragma once
#include <Arduino.h>

class FlashMedium {
  public:
    // Makes both ready. Once, before anything else: the first start of a board formats LittleFS (a few sectors, not the
    // whole partition: some tenths of a second whatever its size).
    virtual void begin() = 0;

    // Both give the size of what is stored under this name, 0 for nothing. data is only whole when that size is not over `size`.
    virtual size_t readValue(const char *name, void *data, size_t size) = 0;
    virtual size_t readFile(const char *name, void *data, size_t size) = 0;

    virtual bool writeValue(const char *name, const void *data, size_t size) = 0;

    // Replaces the file. true does not prove that it is whole: LittleFS tells no error for the last bytes, which leave at the close.
    virtual bool writeFile(const char *name, const void *data, size_t size) = 0;

    // The same bytes added to its end: a long file is written by pieces, so that no one write keeps the two cores stopped for long
    virtual bool appendFile(const char *name, const void *data, size_t size) = 0;

    virtual bool renameFile(const char *from, const char *to) = 0;   // takes the place of `to`, which stays if it fails
    virtual void removeFile(const char *name) = 0;                   // nothing if there is none

    // A file that readFile() gives nothing of, although it is there: it is damaged, which is not the same as no file
    virtual bool fileExists(const char *name) = 0;
    // What happened to the files at begin(), in words, "" = nothing: they are all gone, or none can be read
    virtual const char *filesProblem() const = 0;

  protected:
    ~FlashMedium() {}
};

FlashMedium &flashMedium();
