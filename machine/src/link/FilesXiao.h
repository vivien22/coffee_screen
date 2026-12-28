/*
  FilesXiao: the files the link keeps in LittleFS, beside those of the machine (storage/FlashZonesXiao.h, which never share a name with them): the fast
  curves of the last coffees, one text file each, with the names and the limits of the bridge (bridge/src/bridge/FastFiles.h).

  Every write looks at the FlashGate and is a small piece: a coffee that starts in the middle leaves the file open, and the rest is written after it.
  The task of the web server only.
*/

#pragma once
#include <Arduino.h>
#include "../../../bridge/src/bridge/FastCurve.h"
#include "../../../bridge/src/bridge/FastFiles.h"

static const int FAST_LISTED = FAST_FILES_MAX + 2;

extern FastCurve fastCurve;   // filled by the main loop (LinkXiao), emptied here: its own two buffers are the hand-over

void filesUpdate();                      // one step, at each pass of the task
int listFastFiles(FastFile *files);      // FAST_LISTED at most
bool makeRoom(size_t needed);            // removes the oldest fast curves until that much is free; false: the gate has closed meanwhile
size_t filesFree();
uint32_t clockSeconds();                 // since 1970, 0 before the clock is set by the network
