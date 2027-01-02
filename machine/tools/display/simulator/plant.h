// plant: the machine around the board. The water (tank, pump, OPV, puck, cup), the boiler and the scale, driven by the pins the firmware
// moves and read by it through its sensors.
//
// Just enough for the screen to live a plausible coffee: the numbers come from the measurements of the repository where there are some, the
// others are chosen for a coffee of 36 g in about 30 s. It is NOT a model to tune the regulations with (tools/mpc is, for the boiler).

#pragma once
#include <string>
#include "src/common/model/MachineSnapshot.h"

// Call before the firmware starts
void plantBegin();

// One millisecond more
void plantStep();

// The board restarts: the readings and the steps of the model begin with it, else their place in its passes would be the one of the PC
void plantRestart();

// Whether a portafilter is on depends on what runs, as with a careful user: only an extraction has one
void plantFollow(const MachineSnapshot &snapshot);

// What the firmware printed on its console: the scale answers to TARE
void plantHears(const std::string &printed);

void plantSetScale(bool on);          // connected, or gone
bool plantScale();
void plantSetCup(bool there);           // an empty cup put on the scale, or the cup taken with its coffee
bool plantCup();
void plantSetHand(double grams);      // a hand on the cup: the scale reads that much more, or less when it is lifted (0: nobody)
void plantSetPuck(double factor, double erosion);   // how much the wet puck resists, 1: the usual one; how fast the water opens it, 0: never
void plantSetWand(bool open);         // the tap of the steam wand: the water of the boiler goes out by it
void plantSetTransducer(bool there);  // false: its wire is cut, it reads 0 V
void plantSetWater(bool on);          // false: the pump finds no water
bool plantWater();
void plantHoldProbe(double celsius);  // the probe stays there, whatever the heater does (0: the boiler decides again)
void plantSetBoiler(double celsius);  // the boiler is at that temperature now, and goes on from there
void plantSetTank(int percent);       // the level its sensor sees; -1: no sensor. The firmware looks for it at its start only
int plantTank();

// Ready for a recorded coffee (replay.h): with the scale or not, the probe where it was at its start (0: not recorded)
void plantReplay(bool weighed, double celsius);

std::string plantText();              // for the page: pressure, flow, cup
