// trace: what the machine did, pass by pass, for a script that checks it (trials_simulator.py). The picture and the state of the page are
// those of one moment: a pump on for 100 ms behind the welcome picture would never be seen there.

#pragma once
#include <string>
#include "src/common/model/MachineSnapshot.h"

// Call at the end of each pass: keeps a line when something that is on or off, or a phase, is not as in the pass before
void traceFollow(const MachineSnapshot &snapshot);

// The machine as it is now, as a JSON object
std::string traceNow(const MachineSnapshot &snapshot);

// The same, for a script that has stopped the machine: `halfDrawn` is true in the middle of a pass that has begun to draw (/step). The glass
// then holds a part of the old picture and a part of the new one, for some ms: not a look of the interface. `clock`: now, "ms" is the start of the pass.
std::string traceStop(const MachineSnapshot &snapshot);

// The lines since the last call, as a JSON list of the same objects
std::string traceTake();
