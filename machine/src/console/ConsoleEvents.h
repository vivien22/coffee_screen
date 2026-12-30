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
    T <ms> <steps> <probe> <setpoint> <applied> <asked> <flow> <flags> <d> <m>      e.g. "T 812300 1 9693 9800 412 385 1840 6 -231 87"
      the regulator of the boiler, one line per step (4 per second), only after the console line "t 1" (model/BoilerStep.h)
      ms        the clock of the machine
      steps     of the model, made at this moment with the same values: 1, more after a late pass
      probe     the filtered temperature and its setpoint, hundredths of a degree
      applied   the part of the time since the last step the relay was really on, per mille; asked: the power the model asks, per mille
      flow      the water entering the boiler, thousandths of ml/s
      flags     a sum: 1 the model restarted just before this step (or before one that was lost, if ms jumps), 2 heat allowed, 4 the water is
                heated for (not about to stop), 8 cooldown, 16 probe silent (the model went on without it), 32 full power of the steaming mode
      d, m      what the observer has learned, after the step: tenths of W, tenths of W per ml/s
      Without a valid temperature the model does not run: no line, and the next one says that it restarted.

  The bridge, the app and the journal page read these lines: change all sides together. Nobody reading: they are dropped, within the
  time platform/ConsoleOut.h allows. A sample or a step NEVER waits for the USB: the line goes out whole if there is room for it, else it is lost and
  the ms of the next one jump.

  This class goes with the R4: on the ESP32 LinkXiao (link/) tares the scale and keeps the samples itself, with the text of sampleLine().
*/

#pragma once
#include <stddef.h>
#include "../common/model/MachineEvents.h"

// The line of a sample, without its newline. The longest one, every value at its largest, is about 60 characters
static const size_t SAMPLE_LINE_SIZE = 96;
void sampleLine(char (&line)[SAMPLE_LINE_SIZE], const LiveSample &sample);
void boilerLine(char (&line)[SAMPLE_LINE_SIZE], const BoilerStep &step);

class ConsoleEvents : public MachineEvents {
  public:
    void tareScale(bool idle) override;
    void sample(const LiveSample &sample) override;
    void samplesOver(bool kept, uint8_t sequence, bool idle) override;
    void journalChanged() override;
    bool boilerStep(const BoilerStep &step) override;
};
