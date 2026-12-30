// Whether the headers of a request are all there. The web server of the core reads them with a wait of 5 s a line: a request cut in its
// headers (a phone that leaves the Wi-Fi) held loop() and every other client for 10 s (seen 2026-12-30, tools/bridge_stress.py). So it is
// given a request only once the headers are complete. No Arduino in it: tested on the PC (test/test_header_wait.cpp).
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

class HeaderWait {
  public:
    enum Verdict { WAIT, READ, DROP };

    static const uint32_t IDLE_MS = 2000;   // nothing more came for this long: the client is gone
    static const uint32_t TOTAL_MS = 5000;  // the headers are not whole this long after their first bytes: dropped, even if bytes still come
    static const uint32_t SILENT_MS = 1000; // a client that has said nothing yet leaves its place after this long, if another one waits

    // A client that has sent nothing. Browsers open such connections in advance: harmless alone (the core closes them after 5 s), but
    // they held the others meanwhile.
    static bool silentTooLong(uint32_t sinceMs, uint32_t nowMs, bool otherWaits) { return otherWaits && nowMs - sinceMs >= SILENT_MS; }

    // A new client
    void reset() { length_ = 0; }

    // seen: the first bytes received, not consumed, seenLength of them out of seenSize at most; received: all the bytes received. The
    // look shows one packet only: when more has come than what is seen, the core reads it as it always did.
    Verdict look(const char *seen, size_t seenLength, size_t seenSize, size_t received, uint32_t nowMs) {
      if (seenLength == 0) {
        return WAIT;   // nothing yet: see silentTooLong()
      }
      if (seenLength >= seenSize || received > seenLength || complete(seen, seenLength)) {
        return READ;
      }
      if (seenLength != length_) {
        if (length_ == 0) {
          startedMs_ = nowMs;
        }
        length_ = seenLength;
        grownMs_ = nowMs;
      }
      return nowMs - grownMs_ >= IDLE_MS || nowMs - startedMs_ >= TOTAL_MS ? DROP : WAIT;
    }

  private:
    size_t length_ = 0;
    uint32_t startedMs_ = 0;   // the first bytes, and the last ones that came
    uint32_t grownMs_ = 0;

    static bool complete(const char *text, size_t length) {
      for (size_t i = 0; i + 4 <= length; i++) {
        if (memcmp(text + i, "\r\n\r\n", 4) == 0) {
          return true;
        }
      }
      return false;
    }
};
