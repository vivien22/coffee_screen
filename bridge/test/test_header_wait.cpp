// When a request is given to the web server of the core (src/bridge/HeaderWait.h)
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "HeaderWait.h"

static const char WHOLE[] = "GET /state HTTP/1.1\r\nHost: x\r\n\r\n";
static const char CUT[] = "GET /state HTTP/1.1\r\nHo";

// All that was received is seen, in a buffer of 1024 bytes
static HeaderWait::Verdict look(HeaderWait &wait, const char *text, size_t length, uint32_t now) {
  return wait.look(text, length, 1024, length, now);
}

int main() {
  {   // complete at once, and with a body behind the headers
    HeaderWait wait;
    assert(look(wait, WHOLE, strlen(WHOLE), 1000) == HeaderWait::READ);
    const char post[] = "POST /update HTTP/1.1\r\n\r\n--boundary";
    wait.reset();
    assert(look(wait, post, strlen(post), 1000) == HeaderWait::READ);
  }
  {   // complete in two looks, growing
    HeaderWait wait;
    assert(look(wait, WHOLE, 10, 1000) == HeaderWait::WAIT);
    assert(look(wait, WHOLE, strlen(WHOLE) - 1, 1100) == HeaderWait::WAIT);
    assert(look(wait, WHOLE, strlen(WHOLE), 1200) == HeaderWait::READ);
  }
  {   // cut: dropped after 2 s, not before
    HeaderWait wait;
    assert(look(wait, CUT, strlen(CUT), 1000) == HeaderWait::WAIT);
    assert(look(wait, CUT, strlen(CUT), 2999) == HeaderWait::WAIT);
    assert(look(wait, CUT, strlen(CUT), 3000) == HeaderWait::DROP);
  }
  {   // bytes that still come restart the wait
    HeaderWait wait;
    assert(look(wait, CUT, 5, 1000) == HeaderWait::WAIT);
    assert(look(wait, CUT, 6, 2900) == HeaderWait::WAIT);
    assert(look(wait, CUT, 6, 4899) == HeaderWait::WAIT);
    assert(look(wait, CUT, 6, 4900) == HeaderWait::DROP);
  }
  {   // bytes that come one by one: dropped 5 s after the first, but read if the headers are whole by then; a new client has its own 5 s
    HeaderWait wait;
    for (uint32_t i = 0; i < 5; i++) {
      assert(look(wait, CUT, 5 + i, 1000 + i * 1000) == HeaderWait::WAIT);
    }
    assert(look(wait, CUT, 10, 5999) == HeaderWait::WAIT);
    assert(look(wait, WHOLE, strlen(WHOLE), 6000) == HeaderWait::READ);
    assert(look(wait, CUT, 11, 6000) == HeaderWait::DROP);
    wait.reset();
    assert(look(wait, CUT, 5, 6001) == HeaderWait::WAIT);
    assert(look(wait, CUT, 6, 7900) == HeaderWait::WAIT);
  }
  {   // a new client with as many bytes as the one before starts its own wait
    HeaderWait wait;
    assert(look(wait, CUT, strlen(CUT), 1000) == HeaderWait::WAIT);
    wait.reset();
    assert(look(wait, CUT, strlen(CUT), 9000) == HeaderWait::WAIT);
  }
  {   // the buffer is full: the core reads
    HeaderWait wait;
    assert(wait.look(CUT, 8, 8, 8, 1000) == HeaderWait::READ);
  }
  {   // more received than seen (a second packet): the core reads
    HeaderWait wait;
    assert(wait.look(CUT, strlen(CUT), 1024, strlen(CUT) + 1, 1000) == HeaderWait::READ);
  }
  {   // silent: it leaves its place after 1 s, only to another client, also when millis() goes back to 0
    assert(!HeaderWait::silentTooLong(1000, 1999, true));
    assert(HeaderWait::silentTooLong(1000, 2000, true));
    assert(!HeaderWait::silentTooLong(1000, 5000, false));
    assert(!HeaderWait::silentTooLong(0xFFFFFF00u, 100, true));
    assert(HeaderWait::silentTooLong(0xFFFFFF00u, 0xFFFFFF00u + 1000, true));
  }
  {   // nothing seen: never dropped by look(), however long
    HeaderWait wait;
    assert(look(wait, CUT, 0, 1000) == HeaderWait::WAIT);
    assert(look(wait, CUT, 0, 100000) == HeaderWait::WAIT);
  }
  {   // millis() goes back to 0
    HeaderWait wait;
    assert(look(wait, CUT, strlen(CUT), 0xFFFFFF00u) == HeaderWait::WAIT);
    assert(look(wait, CUT, strlen(CUT), 100) == HeaderWait::WAIT);
    assert(look(wait, CUT, strlen(CUT), 0xFFFFFF00u + 2000) == HeaderWait::DROP);
  }
  printf("header wait: all tests passed\n");
  return 0;
}
