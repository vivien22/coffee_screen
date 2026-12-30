/*
  LinkXiao: the machine and its outside on the ESP32 (model/MachineLink.h): the Bluetooth scale and the Wi-Fi, held by the board itself. It does what the
  bridge does for the Nano R4, in tasks of the core 0; the machine has the core 1.

      the main loop (core 1)                                              the tasks of the link (core 0)
        takeBattery(), takeWeight()  <── the newest sample, under a short lock ──  the scale (ScaleXiao)
        tareScale()                  ── a flag ─────────────────────────────────>  the scale
        read(): a console line       <── one place (LineMailbox) ────────────────  the web server (WebXiao)
        the text of the console      ── a ring (ConsoleTee, ConsoleRing) ───────>  the web server
        the lines of the journal     ── two words per line (storage/JournalXiao) >  the web server, which reads the file of a curve by itself
        machineIs()                  ── a word (MachineWord), a flag (FlashGate) ─>  both
        a profile takes its place    <── one place (storage/ProfileFilesXiao) ──  the web server, which waits for it
        restartAsked()               <── a flag ─────────────────────────────────  the web server, its watch

  No other way in or out: no task of the link touches the machine, and the loop never waits for one of them. Nothing here decides anything of a coffee,
  and a coffee needs none of it: without the scale the flow sensors stop it, without the network nothing changes.
*/

#pragma once
#include "../common/model/MachineLink.h"

class LinkXiao : public MachineLink {
  public:
    void begin() override;
    bool takeBattery(uint8_t &percent) override;
    bool takeWeight(float &grams) override;
    int read(bool lineMayStart) override;
    void machineIs(const MachineNow &now) override;
    bool restartAsked() const override;

    // What the machine says by itself (MachineEvents). No line of the console here: the scale and the web server are told directly
    void tareScale(bool idle) override;
    // The curve and the journal are kept by the machine itself, and read at each request: no copy to fill nor to renew
    void sample(const LiveSample &) override {}
    void samplesOver(bool, uint8_t, bool) override {}
    void journalChanged() override {}
    // The trace of the boiler goes nowhere yet: "t 1" answers TRACE on, and nothing is kept. To be written with the web server (a ring, as bridge/src/bridge/TraceRing.h)
    bool boilerStep(const BoilerStep &) override { return false; }
};
