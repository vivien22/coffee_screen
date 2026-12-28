/*
  UpdatesXiao: what the network can replace: the firmware of the machine, and the phone app it keeps for the phone (POST /update and /app, WebXiao).
  The rules are in GuardedUpload.h: at rest only, dropped by a start.

  The firmware goes in the partition that does not run, 4 KB erased at a time, and the one that runs is not touched: an upload cut or dropped changes nothing.
  Once whole and verified, the restart is asked of the control, which waits until nobody uses the machine; it is chosen for the next start during that
  restart only, so a power cut before it keeps the old one.
  No way back by itself: as on the bridge, the Arduino core takes a new firmware for good as soon as it begins. One that starts but
  does not join the network is replaced by the USB port.

  The task of the web server only.
*/

#pragma once
#include "GuardedUpload.h"

extern GuardedUpload firmwareUpload;
extern GuardedUpload appUpload;

extern const char *const APP_FILE;

void updatesBegin();                // the app kept is found again
void updatesUpdate();               // at each pass of the task: removes at rest what a dropped upload left
const char *appMd5();               // "" : no app kept
bool firmwareWaits();               // a new firmware waits for the restart
const char *uploadedVersion();      // of the firmware received last
