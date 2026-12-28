/*
  HeldServer: how long the request being answered may have waited. The web server answers one request at a time: during a long one (the phone app downloaded by a slow
  phone) the next ones wait in the queue of the network, where nobody sees them, nor whether their sender is still there. All that is known is when the server
  was last idle, nothing waiting: a request is no older than that.

  No Arduino here: test/test_link_console.cpp.
*/

#pragma once
#include <stdint.h>

class HeldServer {
  public:
    static const uint32_t LATE_MS = 2000;

    void idle(uint32_t now) { idleAt_ = now; }   // no request in progress, and none waiting
    bool late(uint32_t now) const { return (uint32_t)(now - idleAt_) >= LATE_MS; }

  private:
    uint32_t idleAt_ = 0;
};
