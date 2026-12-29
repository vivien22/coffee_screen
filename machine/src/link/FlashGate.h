/*
  FlashGate: may a task of the link write in the flash now? A write or an erase of the flash stops BOTH cores of the ESP32-S3 for its duration, the
  main loop included. The main loop says it twice per pass (MachineLink::machineIs()); every task of the link looks here just before EACH small
  write (4 KB at most), not once for a whole file.

  A start that comes during such a write may wait for the erase or the write in progress in the chip, which stops both cores, some tens of ms, as after the settings the
  control writes at a start. It does not wait for the rest of the operation on the file (hw/platform/xiao_s3/FileLock.h). No write begins once the pump runs.

  Closed until the first pass, so that nothing is written during the setup.
*/

#pragma once
#include <atomic>

class FlashGate {
  public:
    void set(bool open) { open_.store(open); }   // the main loop only
    bool open() const { return open_.load(); }

  private:
    std::atomic<bool> open_{false};
};

extern FlashGate flashGate;
