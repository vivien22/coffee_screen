// When the journal is read again for the copy of the bridge (src/bridge/JournalReads.h)
#include <assert.h>
#include <stdio.h>

#include "JournalReads.h"

int main() {
  {   // nothing asked, then one NEWSHOT: one read, 500 ms later
    JournalReads reads;
    assert(!reads.due(1000));
    reads.newShot();
    assert(!reads.due(1000));
    assert(!reads.due(1499));
    assert(reads.due(1500));
    reads.started(1500);
    reads.succeeded();
    assert(!reads.due(1501));
    assert(!reads.due(60000));
  }
  {   // a NEWSHOT during a read that succeeds: read again
    JournalReads reads;
    reads.newShot();
    reads.due(0);
    assert(reads.due(500));
    reads.started(500);
    reads.newShot();
    reads.succeeded();
    assert(!reads.due(3000));
    assert(reads.due(3500));
    reads.started(3500);
    reads.succeeded();
    assert(!reads.due(60000));
  }
  {   // a read that fails: 3 tries, 5 s apart; a NEWSHOT during the last one gives them all again
    JournalReads reads;
    reads.askAt(100);
    assert(!reads.due(99));
    for (uint32_t at = 100; at <= 10100; at += 5000) {
      assert(!reads.noTryLeft());
      assert(!reads.due(at - 1));
      assert(reads.due(at));
      reads.started(at);
    }
    assert(reads.noTryLeft());
    assert(!reads.due(60000));
    reads.newShot();
    assert(!reads.due(60000));
    assert(reads.due(60500));
    assert(!reads.noTryLeft());
  }
  {   // millis() goes back to 0 between the NEWSHOT and the read
    JournalReads reads;
    reads.newShot();
    assert(!reads.due(0xFFFFFF00u));
    assert(!reads.due(0xFFFFFFFFu));
    assert(reads.due(0xFFFFFF00u + 500));
  }
  printf("journal reads: all tests passed\n");
  return 0;
}
