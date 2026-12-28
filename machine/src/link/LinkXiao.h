/*
  LinkXiao: the machine and its outside on the ESP32 (model/MachineLink.h): the Bluetooth scale, held by the board itself.

  Nothing here decides anything of a coffee, and a coffee needs none of it: without a scale the volume of the flow sensors stops it, as on the R4.
  What the control tells by itself goes straight to whom it is for: the tare to the scale; the samples and the journal that changed are still lines
  of the console (console/ConsoleEvents.h).
*/

#pragma once
#include "../common/model/MachineLink.h"
#include "../console/ConsoleEvents.h"

class LinkXiao : public MachineLink {
  public:
    void begin() override;
    bool takeBattery(uint8_t &percent) override;
    bool takeWeight(float &grams) override;
    void machineIs(bool flashQuiet) override;

    void tareScale(bool idle) override;
    void sample(const LiveSample &sample) override { lines_.sample(sample); }
    void samplesOver(bool kept, uint8_t sequence, bool idle) override { lines_.samplesOver(kept, sequence, idle); }
    void journalChanged() override { lines_.journalChanged(); }

  private:
    ConsoleEvents lines_;
};
