// ExpanderInputs with a modelled AW9523: its registers, its restarts, its silences. What the loop sees must never be a contact that nobody closed.
#include "src/hw/platform/xiao_s3/ExpanderInputs.h"
#include "TestSupport.h"

static const uint16_t START = 1u << PIN_START_BUTTON, SELECT = 1u << PIN_SELECT_BUTTON, STEAM = 1u << PIN_STEAM_SWITCH, ON = 1u << PIN_MACHINE_ON;

struct Chip {
  uint8_t reg[256];
  uint16_t closed = 0;                     // the contacts of the machine
  bool answers = true;
  Chip() { restart(); }
  void restart() { for (int i = 0; i < 256; i++) reg[i] = 0; }   // every pin an output at 0
  uint16_t pair(uint8_t r) const { return (uint16_t)(reg[r] | reg[r + 1] << 8); }
  uint16_t levels() const { const uint16_t in = pair(4); return (uint16_t)((~closed & in) | (pair(2) & ~in)); }
  bool write(const ExpanderInputs::Write &w) {
    if (!answers) return false;
    if (w.bytes[0] == 0x7F) { restart(); return true; }
    CHECK(w.length == 3 && w.bytes[0] % 2 == 0);                 // a pair of ports
    if (w.bytes[0] == 4) CHECK(pair(2) == 0);                    // the outputs are at 0 before the directions
    reg[w.bytes[0]] = w.bytes[1]; reg[w.bytes[0] + 1] = w.bytes[2];
    return true;
  }
};

struct Bench {
  Chip chip;
  ExpanderInputs in;
  uint32_t now = 100000;
  int reads = 0;
  bool restartBetween = false;
  Bench() { in.begin(now); }
  // one slot: at most one service
  void slot(bool intLow = false) {
    if (in.due(now, intLow)) {
      if (in.configuring()) {
        in.written(chip.write(in.nextWrite()), now);
      } else {
        const uint16_t levels = chip.levels();
        if (restartBetween) { chip.restart(); restartBetween = false; }
        in.read(chip.answers, levels, chip.pair(4), now);
        reads++;
      }
    }
    now += 3;
  }
  void run(uint32_t ms, uint16_t allowed = 0xFFFF) {
    for (const uint32_t end = now + ms; now < end;) { slot(); CHECK((in.closed() & ~allowed) == 0); }
  }
};

static void start() {
  Bench b;
  b.chip.closed = ON;
  CHECK(b.in.closed() == 0 && !b.in.known() && !b.in.machineOff());   // nothing read yet: on
  b.run(40);
  CHECK(b.in.known() && b.in.closed() == ON && !b.in.lost(b.now));
  CHECK(b.chip.pair(4) == 0xF9FF && b.chip.pair(6) == 0xFFF0 && b.chip.pair(2) == 0);

  Bench held;                              // held at power-up: open until released, then a push
  held.chip.closed = START | STEAM;
  held.run(60, STEAM);
  CHECK(held.in.closed() == STEAM);        // the switch is given as it is
  held.chip.closed = STEAM; held.run(20, STEAM);
  held.chip.closed = STEAM | START; held.run(20);
  CHECK(held.in.closed() == (STEAM | START));

  Bench settle;                            // no read before 5 ms after the directions, even with INT low
  uint32_t configuredAt = 0;
  while (settle.reads == 0) {
    const bool was = settle.in.configuring();
    settle.slot(true);
    if (was && !settle.in.configuring()) configuredAt = settle.now - 3;
  }
  CHECK(settle.now - 3 - configuredAt >= 5);
}

static void pushes() {
  Bench b;
  b.run(40);
  b.chip.closed = START;
  b.slot(true);                            // INT: at once
  CHECK(b.in.closed() == START);
  b.chip.closed = 0;
  b.run(16);                               // its wire cut: by the poll
  CHECK(b.in.closed() == 0);
  b.chip.closed = 1u << 5 | 1u << 9;       // the spare pins are nobody's business
  b.run(20);
  CHECK(b.in.closed() == 0);
}

// The chip restarts alone, at every moment of the poll, with every set of contacts: no button ever closes, no switch moves
static void restarts() {
  for (int phase = 0; phase < 8; phase++) for (int between = 0; between < 2; between++) for (uint16_t contacts = 0; contacts < 16; contacts++) {
    Bench b;
    b.run(40);
    b.chip.closed = contacts; b.run(20, contacts);
    CHECK(b.in.closed() == contacts);
    for (int i = 0; i < phase; i++) b.slot();
    if (between) b.restartBetween = true; else b.chip.restart();
    bool buttonsOpened = false;
    for (int i = 0; i < 40; i++) {
      b.slot(true);
      CHECK((b.in.closed() & ~contacts) == 0);
      CHECK((b.in.closed() & (STEAM | ON)) == (contacts & (STEAM | ON)));
      buttonsOpened |= (b.in.closed() & (START | SELECT)) == 0;
      if (buttonsOpened) CHECK((b.in.closed() & (START | SELECT)) == 0);   // a button still held does not come back
    }
    CHECK(buttonsOpened && !b.in.configuring() && !b.in.lost(b.now));
    b.chip.closed = 0; b.run(20, STEAM | ON);
    b.chip.closed = START; b.run(20, START);
    CHECK(b.in.closed() == START);         // released, then pushed: it counts
  }
}

static void silences() {
  Bench b;
  b.run(40);
  b.chip.closed = SELECT | STEAM; b.run(20);
  b.chip.answers = false;                  // one or two reads: the last position stands, a button held is not released
  while (b.reads % 2) b.slot();
  const int before = b.reads;
  while (b.reads < before + 2) b.slot();
  CHECK(b.in.closed() == (SELECT | STEAM));
  b.chip.answers = true; b.run(15);
  CHECK(b.in.closed() == (SELECT | STEAM) && !b.in.configuring());

  b.chip.answers = false;
  b.run(30, SELECT | STEAM);
  CHECK(b.in.closed() == STEAM);           // lost: the button open, the switch kept
  CHECK(!b.in.lost(b.now));
  b.chip.closed = SELECT;                  // the switch is opened meanwhile
  b.run(500, STEAM);
  CHECK(b.in.closed() == STEAM && b.in.lost(b.now));
  b.chip.answers = true; b.chip.restart();
  b.run(80, STEAM);
  CHECK(b.in.closed() == 0 && !b.in.lost(b.now));   // the move is seen late; the button is still held
  b.chip.closed = 0; b.run(20, 0);
  b.chip.closed = SELECT; b.run(20);
  CHECK(b.in.closed() == SELECT);
}

// The expander comes after the loop has started: the steam switch found closed is not a move
static void blind() {
  Bench b;
  b.chip.answers = false; b.chip.closed = STEAM | ON;
  b.run(600, 0);
  CHECK(b.in.lost(b.now) && !b.in.known());
  b.in.startedBlind();
  b.chip.answers = true;
  b.run(80, ON);
  CHECK(b.in.closed() == ON);
  b.chip.closed = ON; b.run(20, ON);
  b.chip.closed = ON | STEAM; b.run(20);
  CHECK(b.in.closed() == (ON | STEAM));
  b.in.startedBlind();                     // too late: nothing changes
  b.run(20);
  CHECK(b.in.closed() == (ON | STEAM));
}

// The ON/OFF switch: an expander that does not answer, or that restarts, is not a switch that moves
static void onOff() {
  Bench b;
  b.chip.closed = ON; b.run(60);
  CHECK(!b.in.machineOff());
  b.chip.answers = false; b.run(700);
  CHECK(b.in.lost(b.now) && !b.in.machineOff());
  b.chip.answers = true; b.chip.restart(); b.run(80);
  CHECK(!b.in.machineOff());
  b.chip.closed = 0; b.run(20);
  CHECK(b.in.machineOff());
  b.chip.restart();                        // all its pins read closed
  for (int i = 0; i < 30; i++) { b.slot(); CHECK(b.in.machineOff()); }
  b.chip.answers = false; b.run(700);
  CHECK(b.in.machineOff());
  b.chip.answers = true; b.chip.closed = ON; b.run(80);
  CHECK(!b.in.machineOff());               // moved meanwhile: seen late
}

static void wrap() {
  Bench b;
  b.now = 0xFFFFFF00u; b.in.begin(b.now);
  for (int i = 0; i < 200; i++) { b.slot(); CHECK(!b.in.lost(b.now)); }
  CHECK(b.in.known() && b.now < 1000 && b.reads > 40);
}

int main() {
  start();
  pushes();
  restarts();
  silences();
  blind();
  onOff();
  wrap();
  printf(fails ? "%d FAILED\n" : "all passed\n", fails);
  return fails != 0;
}
