/*
  WifiXiao: joins the Wi-Fi and keeps it, with the rules the bridge has in service: of the known networks the access point heard best; the one of the last time
  is preferred unless it is heard badly; a bad signal is left for one clearly better, never a good one.

  Two differences, because the machine is on this chip: the access point to prefer is written at rest only (FlashGate), and no scan is made while a coffee runs
  (the radio is the one of the scale). The networks and the password of the updates are those of the bridge: bridge/src/bridge/wifi_secrets.h
  (not in git; without it the example, which joins nothing).
*/

#pragma once

// The name on the network, without .local (build flag of platformio.ini)
#ifndef LINK_HOST_NAME
#define LINK_HOST_NAME "coffee-screen"
#endif

void wifiBegin();       // the task of the web server, once
void wifiUpdate();      // the same, at each pass: never waits
void wifiHold();        // an upload goes on: no move to another access point for a minute
