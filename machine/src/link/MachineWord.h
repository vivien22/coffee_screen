/*
  MachineWord: what the web server tells of the machine without asking the console, in ONE word that the main loop replaces twice per pass: whoever reads it
  has values of the same moment.
  No Arduino here: test/test_link_console.cpp.
*/

#pragma once
#include <atomic>
#include <stdint.h>
#include "../common/model/MachineLink.h"
#include "../console/HeatLine.h"

class MachineWord {
  public:
    void set(const MachineNow &now) {
      const int degrees = now.temperatureValid ? heatDegrees(now.celsius) : 0;
      word_.store((uint32_t)(uint16_t)(int16_t)degrees | (now.temperatureValid ? VALID : 0) | (now.boiler ? BOILER : 0) | (now.machineOff ? OFF : 0) |
                  (now.probeSilent ? PROBE_SILENT : 0));
    }

    bool machineOff() const { return (word_.load() & OFF) != 0; }
    bool probeSilent() const { return (word_.load() & PROBE_SILENT) != 0; }

    // The answer to the console command h
    void heat(char *line, size_t size) const {
      const uint32_t word = word_.load();
      heatLine(line, size, (word & VALID) != 0, (int16_t)(uint16_t)word, (word & BOILER) != 0);
    }

  private:
    static const uint32_t VALID = 1UL << 16, BOILER = 1UL << 17, OFF = 1UL << 18, PROBE_SILENT = 1UL << 19;
    std::atomic<uint32_t> word_{0};
};
