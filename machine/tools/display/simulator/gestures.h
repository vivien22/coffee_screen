// gestures: the hand on the encoder, the buttons and the switch. It only moves the levels of the pins, at their times on the clock of the board:
// what a gesture means (debounce, long push, double push, the filters of the encoder) is judged by the drivers of the firmware.

#pragma once
#include <string>

// Call at each millisecond of the board
void moveHand();

// One gesture, in words; false when it is not one:
//   start|select|encoder  down|up|short|long|double
//   turn <detents>        to the right, or to the left when negative
//   steam on|off
bool gesture(const std::string &words);

bool steamSwitchClosed();
