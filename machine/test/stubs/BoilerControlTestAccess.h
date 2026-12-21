// BoilerControlTestAccess: what the host tests reach inside BoilerControl (its `friend struct`): what the observer has learned and
// what it was told. The interface only gives the power asked, in which the unknown power, the correction of the water, the flow and the
// setpoint are mixed: where an error went cannot be read from it. The tests call the helpers under it, not the struct.

#pragma once
#include "src/core/boiler/BoilerControl.h"

struct BoilerControlTestAccess {
  static float unknownW(const BoilerControl &control) { return control.unknownW_; }   // d, W
  static float shareW(const BoilerControl &control) { return control.shareW_; }       // the correction of the water, W per ml/s
  static float waterMl(const BoilerControl &control) { return control.waterMl_; }     // the water of this extraction: back to 0 = a new water
  static float flow(const BoilerControl &control) { return control.flow_; }           // the flow it was given, smoothed (ml/s)
};

// ----- The helpers of the tests -----
static inline float unknownW(const BoilerControl &control) { return BoilerControlTestAccess::unknownW(control); }
static inline float shareW(const BoilerControl &control) { return BoilerControlTestAccess::shareW(control); }
static inline float waterMl(const BoilerControl &control) { return BoilerControlTestAccess::waterMl(control); }
static inline float modelFlow(const BoilerControl &control) { return BoilerControlTestAccess::flow(control); }
