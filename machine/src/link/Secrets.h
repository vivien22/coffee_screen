// The networks and the password of the updates: the file of the bridge (not in git), so that there is one to fill in. Without it, its example: the
// CI builds, and such a firmware joins no network.
#pragma once

#if __has_include("../../../bridge/src/bridge/wifi_secrets.h")
#include "../../../bridge/src/bridge/wifi_secrets.h"
#else
#include "../../../bridge/src/bridge/wifi_secrets.example.h"
#endif
