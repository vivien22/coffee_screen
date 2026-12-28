/*
  HandOver: what the main loop and the tasks of the link share, all of it (LinkXiao.h has the picture). Each object says itself which side calls what.
*/

#pragma once
#include <atomic>
#include "ConsoleRing.h"
#include "FlashGate.h"
#include "LineMailbox.h"
#include "MachineWord.h"

extern LineMailbox lineMailbox;           // a line for the console
extern ConsoleRing consoleRing;           // what the console says
extern MachineWord machineWord;           // what the machine is
extern std::atomic<bool> restartWanted;   // the board is to be restarted, when the control finds it good (never by a task of the link)
extern std::atomic<bool> curveLost;       // a coffee ended before the fast curve of the one before was written
