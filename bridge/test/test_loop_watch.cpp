// When loop() is taken as frozen (src/bridge/LoopWatch.h)
#include <assert.h>
#include <stdio.h>

#include "LoopWatch.h"

int main() {
  {   // frozen after 60 s without a sign of life
    LoopWatch watch;
    watch.alive(1000);
    assert(!watch.frozen(1000));
    assert(!watch.frozen(60999));
    assert(watch.frozen(61000));
  }
  {   // a slow upload, one piece every 50 s: never frozen while pieces come, then frozen
    LoopWatch watch;
    uint32_t now = 0;
    for (int piece = 0; piece < 20; piece++) {
      watch.alive(now);
      now += 50000;
      assert(!watch.frozen(now));
    }
    assert(watch.frozen(now + 10000));
  }
  {   // the sign of life comes just after the time was read
    LoopWatch watch;
    watch.alive(5001);
    assert(!watch.frozen(5000));
  }
  {   // millis() goes back to 0
    LoopWatch watch;
    watch.alive(0xFFFFFF00u);
    assert(!watch.frozen(100));
    assert(watch.frozen(0xFFFFFF00u + 60000));
  }
  printf("loop watch: all tests passed\n");
  return 0;
}
