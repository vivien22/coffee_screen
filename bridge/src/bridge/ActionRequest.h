// Which requests may make the machine or the scale act. No Arduino in it: tested on the PC (test/test_action_request.cpp).
#pragma once
#include <string.h>

// No password for the console (asked by the user), but a page of another site, opened in a browser on this Wi-Fi, must not reach it: it can make
// that browser send a GET or a form here, never a header of its own. For that the browser first asks (OPTIONS), and the bridge never says
// yes: no answer of it has an Access-Control-Allow header.
static const char ACTION_HEADER[] = "X-Coffee";   // its value: 1

// 0: allowed; else the HTTP status of the refusal
static inline int actionRefusal(bool post, const char *header) {
  if (!post) {
    return 405;
  }
  return strcmp(header, "1") == 0 ? 0 : 403;
}
