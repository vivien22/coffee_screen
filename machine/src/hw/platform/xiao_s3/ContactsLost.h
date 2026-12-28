/*
  ContactsLost: the expander has given no good reading for 500 ms (ExpanderInputs::LOST_MS): the buttons read open whatever the hand does, so the start
  button CANNOT STOP THE PUMP. The control has to stop a pump that runs, as it does when the dimmer is silent (SafetyRules::dimmerFault()), and not let one
  start (the console can: "g start"). NOT CALLED YET: core/ is not changed by this step of the port.

  It is not done here: a push made up by this layer would START the pump when nothing runs.
*/

#pragma once

bool platformContactsLost();
