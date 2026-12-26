/*
  PressureCurve: the pressure of an extraction, sample by sample, as the screen draws it (the graph in live and the one of the result,
  display/PressureGraph): what was measured, and what the profile asked for.

  Plain data that points into the buffer of the recorder (control/FlowRecorder) or of a past coffee (control/PastCoffees),
  without a copy: the RAM of the Nano R4 has no room for the samples twice. The recorder moves its samples when the journal takes them, so the pointer is taken again in EVERY pass
  (MachineControl::takeSnapshot()) and nobody keeps it from one pass to the next without refreshing it. On the ESP32, where the interface
  will be another task, the samples will have to be copied with the snapshot.

  The version says WHICH samples these are: the pointer cannot (the same samples move, other samples come to the same place), nor can their
  number (two coffees may have as many). Whoever changes the content of a buffer takes a new version for it (newCurveVersion()); the
  screen draws a curve again when its version is another one (display/PressureGraph).
*/

#pragma once
#include <stdint.h>

struct PressureCurve {
  const uint8_t *tenths = nullptr;   // tenths of bar, one byte every CURVE_SAMPLE_MS; nullptr: nothing that can be shown
  const uint8_t *setpoints = nullptr;  // the setpoint of the pressure of the same samples, tenths of bar, 0 while no phase regulates the
                                     // pressure; nullptr: none in the whole extraction
  uint16_t count = 0;                // the samples to show: those taken so far
  uint16_t total = 0;                // the samples the whole width of the graph stands for: count, or more while the end is still to come
                                     // (the extraction runs, or its pressure falls while the last drops are counted)
  uint16_t version = 0;              // of these samples (see above); 0: no curve yet
  uint16_t recording = 0;            // the version its first sample came after: two curves with the same one are the same curve, the longer
                                     // of the two with more samples at its end (the screen then draws only those). 0: not known, the
                                     // screen draws it whole

  bool makesLine() const { return tenths != nullptr && count >= 2; }   // a single sample is no graph
};

// The version of a content that is new. ONE count for all the buffers: the curve of a past coffee never has the version of the result it
// takes the place of. (It wraps around: the screen only compares it with the last one it was given.)
inline uint16_t newCurveVersion() {
  static uint16_t last = 0;
  return ++last;
}
