// Which names the bridge answers to. No Arduino in it: tested on the PC (test/test_host_name.cpp).
#pragma once
#include <string.h>
#include <strings.h>

// The header X-Coffee stops the pages of other sites (ActionRequest.h), but for one trick, DNS rebinding: a hostile site makes its own name lead
// to the address of the bridge, and the browser then takes the bridge for that site, header and answers included. The browser still
// writes that name in the header Host: a name that is not one of the bridge is refused, on every route.

// a.b.c.d, each from 0 to 255: the only way a browser writes an IPv4 address
static inline bool isIpv4(const char *text, size_t length) {
  int numbers = 0, digits = 0, value = 0;
  for (size_t i = 0; i <= length; i++) {
    if (i < length && text[i] >= '0' && text[i] <= '9') {
      value = value * 10 + (text[i] - '0');
      if (++digits > 3 || value > 255) {
        return false;
      }
    } else if ((i == length || text[i] == '.') && digits > 0) {
      numbers++;
      digits = value = 0;
    } else {
      return false;
    }
  }
  return numbers == 4;
}

// host: the header Host, with or without a port; name: the one the bridge announces, without its .local.
// - Any numeric address, not only the present one: rebinding needs a name, and so the address always works, also when it has just changed.
// - The name alone (the one the bridge gives to the router) or with .local. No other ending: coffee-screen.example.com belongs to its owner.
// - None, or empty: allowed, no browser leaves it out. Only a hand-made client does, and that one could write any name.
static inline bool hostIsBridge(const char *host, const char *name) {
  size_t length = strcspn(host, ":");
  if (host[length] == ':' && host[length + 1 + strspn(host + length + 1, "0123456789")] != '\0') {
    return false;   // (not a port)
  }
  if (length == 0) {
    return host[0] == '\0';
  }
  if (isIpv4(host, length)) {
    return true;
  }
  if (host[length - 1] == '.') {
    length--;   // the full form of a name
  }
  const size_t bare = strlen(name);
  if (length < bare || strncasecmp(host, name, bare) != 0) {
    return false;
  }
  static const char LOCAL[] = ".local";
  return length == bare || (length == bare + sizeof(LOCAL) - 1 && strncasecmp(host + bare, LOCAL, sizeof(LOCAL) - 1) == 0);
}
