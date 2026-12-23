/*
  PressureCurve: the pressure of an extraction, sample by sample, as the screen draws it (the graph of the result,
  display/PressureGraph): the one in progress or the last one, and the coffee before it.

  Plain data that points into the buffer of the recorder (control/FlowRecorder) or of the previous coffee (control/ExtractionJournal),
  without a copy: the RAM of the Nano R4 has no room for the samples twice. The recorder moves its samples when the journal takes them, so the pointer is taken again in EVERY pass
  (MachineControl::takeSnapshot()) and nobody keeps it from one pass to the next without refreshing it. On the ESP32, where the interface
  will be another task, the samples will have to be copied with the snapshot.
*/

#pragma once
#include <stdint.h>

struct PressureCurve {
  const uint8_t *tenths = nullptr;   // tenths of bar, one byte every CURVE_SAMPLE_MS; nullptr: nothing that can be shown
  uint16_t count = 0;                // the samples taken so far

  bool makesLine() const { return tenths != nullptr && count >= 2; }   // a single sample is no graph
};
