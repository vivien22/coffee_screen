/*
  ConsoleEvents: what the machine says by itself (model/MachineEvents.h), as lines of the USB console, for the bridge and the phone app.

    TARE                      the scale is to be tared
    S <ms> <in> <out> <bar> <g> <pump> <setpoint> <celsius> <heat>      e.g. "S 12300 5210 1874 902 184 85 90 931 40"
      ms        since the start of the extraction, without its pauses; 0 for the first sample, whenever it is due: a new extraction.
                It is lost like any other if the console is busy
      in, out   the water that went through each sensor since the start, hundredths of ml (the sensors are read every FLOW_UPDATE_MS)
      bar       hundredths of bar
      g         the weight in the cup since the start, tenths of g, may be negative
      pump      %
      setpoint  of the pressure, tenths of bar
      celsius   tenths of a degree
      heat      the power asked of the heater, %
      "-" for a value that does not exist: no recent weight, no transducer, no phase that regulates the pressure, no valid temperature.
    S END <n>  /  S DROP      the samples are over: those of the line n of the journal, or to be dropped
    NEWSHOT                   the journal has changed: it can be read again

  The bridge, the app and the journal page read these lines: change all sides together. Nobody reading: they are dropped, within the
  time platform/ConsoleOut.h allows. A sample NEVER waits for the USB: the line goes out whole if there is room for it, else it is lost and the ms
  of the next one jump.

  This class goes with the R4: on the ESP32 LinkXiao (link/) tares the scale and keeps the samples itself, with the text of sampleLine().
*/

#pragma once
#include <stddef.h>
#include "../common/model/MachineEvents.h"

// The line of a sample, without its newline. The longest one, every value at its largest, is about 60 characters
static const size_t SAMPLE_LINE_SIZE = 96;
void sampleLine(char (&line)[SAMPLE_LINE_SIZE], const LiveSample &sample);

class ConsoleEvents : public MachineEvents {
  public:
    void tareScale(bool idle) override;
    void sample(const LiveSample &sample) override;
    void samplesOver(bool kept, uint8_t sequence, bool idle) override;
    void journalChanged() override;
};
