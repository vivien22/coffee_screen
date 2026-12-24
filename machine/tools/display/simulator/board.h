// board: the Nano R4 the firmware believes it runs on. Its clock, which waits for the one of the PC; what happens while the firmware is busy.
//
// The clock is simulated: only spend() moves it. So what the machine does depends on the simulated times alone, never on how fast the PC
// is, and slowing the simulation down shows the same thing slower.

#pragma once
#include <functional>
#include <mutex>

// Held by the firmware while it runs, let go while it waits for the clock of the PC: whoever looks at the machine from another thread
// (the page) takes it first
extern std::mutex boardLock;

// Call once, before anything else
void boardStart();

// The clock of the board, in microseconds
double boardMicros();

// The firmware is busy for that long: the clock moves, the world goes on (boardEveryMs), and the clock of the PC is waited for
void boardSpend(double micros);

// Forward to the next whole millisecond. A board that starts there makes the same passes, at the same microsecond, each time it is given the
// same orders at the same moments after its start: what a script sees can be seen again.
void boardWholeMs();

// Called at each millisecond of the board, also in the middle of a drawing, as an interrupt is
void boardEveryMs(void (*world)());

// One second of the board lasts 1 / speed second of the PC; 0 = as fast as the PC can
void boardSetSpeed(double speed);
double boardSpeed();

// Paused, the clock of the board stands still: spend() does not come back, in the middle of a drawing too
void boardPause(bool paused);
bool boardPaused();
void boardWaitForPause();      // from another thread, which holds boardLock
void boardWaitWhilePaused();   // for the end of a pass: spend() only looks at each millisecond
