// The journal of the last extractions (Journal.cpp): a ring of JOURNAL_COUNT (49) entries of 20 bytes in the EEPROM, the last one first.
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <vector>
#include "EEPROM.h"
#include "src/core/storage/Journal.h"
#include "CurveFlags.h"
#include "TestSupport.h"

static JournalEntry entry(uint8_t reason, uint16_t in) {
  JournalEntry e; memset(&e, 0, sizeof(e));
  e.reason = reason; e.phase = 3; e.target = 60; e.preinfusion = 40; e.wait = 5; e.duration = 27; e.inTenths = in; e.outTenths = 541;
  e.loss = 145; e.cupTenths = 1234; e.delay100 = 37; e.tempStart = 88; e.tempEnd = 91;
  return e;
}

// ---- One block operation per call of stepCurve(), whatever the length and the place of the record (up to three blocks, then the head)

static uint8_t curveOut[CURVE_BYTES], curveBack[CURVE_BYTES];

static void makeSamples(uint8_t seed) {
  for (uint16_t i = 0; i < CURVE_BYTES; i++) curveOut[i] = (uint8_t)(seed + i * 13 + i / 256);
}

// A blank flash whose newest record ends just before `address`: the next one starts there. The checksum of a record does not cover its
// place, so a short one written by the journal can be moved.
static void nextCurveAt(int address) {
  memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
  if (address == CURVE_ADDRESS) return;   // blank: the start of the area
  Journal j;
  j.beginCurve(1, curveOut, 1); j.flushCurve();
  const int size = CURVE_HEADER_SIZE + curveDataBytes(1, curveFlags(false, false)), at = address - size;
  uint8_t record[16]; memcpy(record, EEPROM.mem + CURVE_ADDRESS, size); memset(EEPROM.mem + CURVE_ADDRESS, 0xFF, size);
  memcpy(EEPROM.mem + at, record, size);
  EEPROM.mem[CURVE_HEAD_ADDRESS] = (uint8_t)at; EEPROM.mem[CURVE_HEAD_ADDRESS + 1] = (uint8_t)(at >> 8);
}

struct CurveKind { bool weighed, pressure, pump, setpoint, heat; };
static uint16_t dataBytes(uint16_t count, const CurveKind &k) { return curveDataBytes(count, curveFlags(k.weighed, k.pressure, k.pump, k.setpoint, k.heat)); }
static void begin(Journal &j, uint8_t sequence, uint16_t count, const CurveKind &k) { j.beginCurve(sequence, curveOut, count, curveFlags(k.weighed, k.pressure, k.pump, k.setpoint, k.heat)); }

struct CurveSweep { int records = 0, threeBlocks = 0, wrapped = 0, tooManyOps = 0, wrong = 0, mostCalls = 0; };

// One curve that would start at `start` (or at the start of the area when it does not fit there), written step by step, then again at
// once by flushCurve(): the operations of each call, the bytes of the whole flash, what is read back
static void sweepOne(CurveSweep &sweep, int start, uint16_t count, const CurveKind &kind) {
  static uint8_t before[sizeof(EEPROM.mem)], after[sizeof(EEPROM.mem)];
  const int bytes = dataBytes(count, kind), size = CURVE_HEADER_SIZE + bytes;
  makeSamples((uint8_t)(start + count));
  nextCurveAt(start);
  memcpy(before, EEPROM.mem, sizeof(before));
  const int address = start + size > CURVE_AREA_END ? CURVE_ADDRESS : start;
  const int blocks = (address + size - 1) / 1024 - address / 1024 + 1;

  Journal j;
  begin(j, 2, count, kind);
  int calls = 0;
  bool more = true;
  while (more && calls < 10) {
    const int ops = EEPROM.blockOps;
    more = j.stepCurve(); calls++;
    if (EEPROM.blockOps - ops > 1) sweep.tooManyOps++;
    if (more && j.readCurve(2, curveBack, count)) sweep.wrong++;   // not in the chain before its head is written
  }
  memcpy(after, EEPROM.mem, sizeof(after));

  // the record is in one piece at its place, the head points at it, and no other byte has changed
  uint16_t n = 0;
  bool ok = !j.curvePending() && calls == blocks + 1 && j.readCurve(2, curveBack, n) && n == count && memcmp(curveBack, curveOut, bytes) == 0;
  ok = ok && (after[CURVE_HEAD_ADDRESS] | (after[CURVE_HEAD_ADDRESS + 1] << 8)) == address && memcmp(after + address + CURVE_HEADER_SIZE, curveOut, bytes) == 0;
  memcpy(before + address, after + address, size); memcpy(before + CURVE_HEAD_ADDRESS, after + CURVE_HEAD_ADDRESS, 2);
  ok = ok && memcmp(before, after, sizeof(after)) == 0;

  // the start of an extraction writes it at once: whole too, the same bytes
  nextCurveAt(start);
  begin(j, 2, count, kind); j.flushCurve();
  ok = ok && memcmp(EEPROM.mem, after, sizeof(after)) == 0;

  sweep.records++; sweep.threeBlocks += blocks == 3; sweep.wrapped += address != start; sweep.wrong += !ok;
  if (calls > sweep.mostCalls) sweep.mostCalls = calls;
}

static void oneBlockPerCall() {
  const CurveKind everything = {true, true, true, true, true}, notWeighed = {false, true, true, true, true}, flowsOnly = {false, false, false, false, false};
  CurveSweep sweep;
  // every length, from starts all over a block and at the ends of the blocks and of the area
  for (const CurveKind &kind : {everything, notWeighed, flowsOnly}) {
    for (uint16_t count = 1; count <= CURVE_SAMPLES; count++) {
      const int size = CURVE_HEADER_SIZE + dataBytes(count, kind);
      sweepOne(sweep, CURVE_ADDRESS, count, kind);
      for (int start = 2048 + count % 149; start < 3072; start += 149) sweepOne(sweep, start, count, kind);
      for (int d = -1; d <= 1; d++) {
        sweepOne(sweep, 5120 - size + d, count, kind);             // ends at the end of a block, or a byte beside
        sweepOne(sweep, 4096 - CURVE_HEADER_SIZE + d, count, kind);   // the data starts with a block; its header is cut
        sweepOne(sweep, CURVE_AREA_END - size + d, count, kind);   // the last place of the ring; one byte further it starts again
      }
    }
  }
  // the longest one from every place of a block
  for (int start = 3072; start < 4096; start++) sweepOne(sweep, start, CURVE_SAMPLES, everything);
  CHECK(sweep.tooManyOps == 0);
  CHECK(sweep.wrong == 0);
  CHECK(sweep.threeBlocks > 400 && sweep.wrapped == 3 * CURVE_SAMPLES && sweep.mostCalls == 4 && CURVE_PARTS_MAX == 4);
  printf("  one block per call: %d records, %d in three blocks, %d back at the start of the ring\n", sweep.records, sweep.threeBlocks, sweep.wrapped);
}

// The longest coffee, line and curve; its pressures are the sequence, so that a mix of two coffees is seen
static uint8_t longCoffee(Journal &j, bool write) {
  const CurveKind everything = {true, true, true, true, true};
  const uint8_t sequence = j.add(entry(END_TARGET, 1)).sequence;
  makeSamples(sequence);
  memset(curveOut + 2 * CURVE_SAMPLES, sequence + 1, CURVE_SAMPLES);
  begin(j, sequence, CURVE_SAMPLES, everything);
  if (write) j.flushCurve();
  return sequence;
}

// The coffees listed that can be shown, a bit each; a wrong one is a failure
static uint32_t coffeesShown(const Journal &j) {
  uint8_t list[JOURNAL_COUNT]; uint16_t n; uint8_t bar[CURVE_SAMPLES], asked[CURVE_SAMPLES]; JournalEntry line;
  uint32_t shown = 0;
  const uint8_t listed = j.listCoffees(10, list);
  for (uint8_t i = 0; i < listed; i++) {
    if (!j.readCoffee(list[i], line, bar, asked, n)) continue;
    CHECK(n == CURVE_SAMPLES && bar[0] == line.sequence + 1 && bar[CURVE_SAMPLES - 1] == line.sequence + 1);
    shown |= 1UL << line.sequence;
  }
  return shown;
}

// A power cut between any two block operations of a record in three blocks, on a ring that has turned: a coffee is shown whole or not at
// all, the last ones still are, and the next curve is written as if nothing had happened. Once its three blocks are written the new
// record is whole: here it ends exactly where the one it replaced did, so the chain already goes through it before the head says so.
static void powerCutBetweenBlocks() {
  static uint8_t full[sizeof(EEPROM.mem)];
  memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
  { Journal j; for (int i = 0; i < 10; i++) longCoffee(j, true); }   // four to a turn: the next one goes on the third place (three blocks), over #6
  memcpy(full, EEPROM.mem, sizeof(full));
  CHECK(coffeesShown(Journal()) == (1UL << 9 | 1UL << 8 | 1UL << 7 | 1UL << 6));
  for (int written = 0; written <= 4; written++) {
    memcpy(EEPROM.mem, full, sizeof(full));
    { Journal j; longCoffee(j, false);
      const int ops = EEPROM.blockOps;
      for (int i = 0; i < written; i++) j.stepCurve();
      CHECK(EEPROM.blockOps == ops + written); }
    Journal restarted;
    const uint32_t shown = coffeesShown(restarted);
    const uint32_t lastOnes = 1UL << 9 | 1UL << 8 | 1UL << 7;
    CHECK((shown & lastOnes) == lastOnes && (shown & ~lastOnes) == (written >= 3 ? 1UL << 10 : written == 0 ? 1UL << 6 : 0));
    const uint8_t next = longCoffee(restarted, true);
    CHECK(coffeesShown(restarted) & (1UL << next));
  }
}

// A block that is refused is the next one asked again: none is skipped
static void refusedBlock() {
  for (int refused = 0; refused < 4; refused++) {
    makeSamples(7); nextCurveAt(2048 + 1000);
    Journal j; uint16_t n = 0;
    begin(j, 2, CURVE_SAMPLES, {true, true, true, true, true});
    for (int call = 0; call < 5; call++) {
      EEPROM.failOps = call == refused ? 1 : 0;
      CHECK(j.stepCurve() == (call == refused ? Journal::CURVE_REFUSED : call < 4 ? Journal::CURVE_MORE : Journal::CURVE_WRITTEN));
    }
    CHECK(!j.curvePending() && j.readCurve(2, curveBack, n) && n == CURVE_SAMPLES && memcmp(curveBack, curveOut, CURVE_BYTES) == 0);
  }
}

// A line that is refused leaves the ring as it was, and says so: asked again, it gets the slot and the number it would have had
static void refusedLine() {
  memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
  Journal j; JournalEntry e;
  for (int i = 0; i < 256; i++) j.add(entry(END_USER, (uint16_t)i));   // the next one wraps: 0
  static uint8_t before[sizeof(EEPROM.mem)]; memcpy(before, EEPROM.mem, sizeof(before));
  EEPROM.failOps = 1;
  Journal::Added added = j.add(entry(END_TARGET, 777));
  CHECK(!added.written && added.sequence == 0 && EEPROM.failOps == 0 && memcmp(before, EEPROM.mem, sizeof(before)) == 0);
  added = j.add(entry(END_TARGET, 777));
  CHECK(added.written && added.sequence == 0 && j.read(0, e) && e.inTenths == 777 && e.sequence == 0 && j.read(1, e) && e.sequence == 255);
}

// The flags are kept in the data flash: another value for one of them and the curves already there are read wrong
static void flagValuesOfTheFlash() {
  CHECK(CURVE_FLAG_WEIGHED == 0x01);
  CHECK(CURVE_FLAG_PRESSURE == 0x02);
  CHECK(CURVE_FLAG_PUMP == 0x04);
  CHECK(CURVE_FLAG_SETPOINT == 0x08);
  CHECK(CURVE_FLAG_HEAT == 0x10);

  // the third byte of a record (Journal.h), here weighed and with the pump
  memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
  makeSamples(1);
  Journal j;
  j.beginCurve(1, curveOut, 4, curveFlags(true, false, true));
  j.flushCurve();
  CHECK(EEPROM.mem[CURVE_ADDRESS + 2] == 0x05);
}

int main() {
  Journal j; JournalEntry e;
  CHECK(sizeof(JournalEntry) == 20 && JOURNAL_COUNT == 49);
  flagValuesOfTheFlash();
  // a blank EEPROM: nothing in the journal
  memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
  CHECK(!j.read(0, e) && !j.read(5, e) && !j.read(JOURNAL_COUNT, e));
  // one entry: all the fields come back, the sequence starts at 0
  j.add(entry(END_TARGET, 1023));
  CHECK(j.read(0, e) && e.reason == END_TARGET && e.phase == 3 && e.target == 60 && e.preinfusion == 40 && e.wait== 5 && e.duration == 27);
  CHECK(e.inTenths == 1023 && e.outTenths == 541 && e.loss == 145 && e.cupTenths == 1234 && e.delay100 == 37 && e.tempStart == 88 && e.tempEnd == 91 && e.sequence == 0);
  CHECK(e.cal == 0);                                                     // CAL not entered
  CHECK(!j.read(1, e));                                                  // only one
  // three more: the last one first, the order is the one of the writes
  j.add(entry(END_USER, 100)); j.add(entry(END_NO_WATER, 200)); j.add(entry(END_MAX_TIME, 300));
  CHECK(j.read(0, e) && e.reason == END_MAX_TIME && e.inTenths == 300 && e.sequence == 3);
  CHECK(j.read(1, e) && e.reason == END_NO_WATER && e.inTenths == 200 && e.sequence == 2);
  CHECK(j.read(2, e) && e.reason == END_USER && e.inTenths == 100 && e.sequence == 1);
  CHECK(j.read(3, e) && e.reason == END_TARGET && e.inTenths == 1023 && e.sequence == 0);
  CHECK(!j.read(4, e));
  // more than the ring holds: only the last JOURNAL_COUNT remain, the oldest ones are overwritten
  for (int i = 4; i < 250; i++) j.add(entry(END_USER, (uint16_t)i));
  for (int age = 0; age < JOURNAL_COUNT; age++) {
    CHECK(j.read(age, e) && e.inTenths == (uint16_t)(249 - age) && e.sequence == (uint8_t)(249 - age));
  }
  CHECK(!j.read(JOURNAL_COUNT, e));
  // the entries and their position are inside the first 1024 bytes of the EEPROM, after the settings (0..19)
  CHECK(24 + 1 + JOURNAL_COUNT * (int)sizeof(JournalEntry) <= 1024);
  // the sequence wraps at 256
  for (int i = 250; i < 300; i++) j.add(entry(END_USER, (uint16_t)i));
  CHECK(j.read(0, e) && e.sequence == (uint8_t)299 && j.read(1, e) && e.sequence == (uint8_t)298);
  // a damaged position of the ring (out of range) starts again at the first slot: no crash, the new entry is the last one
  EEPROM.mem[24] = 177;
  j.add(entry(END_USER, 5));
  CHECK(j.read(0, e) && e.inTenths == 5);
  // a slot of the ring that was never written (0xFF) is empty
  memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem)); j.add(entry(END_TARGET, 1));
  CHECK(j.read(0, e) && !j.read(1, e) && !j.read(JOURNAL_COUNT - 1, e));
  // every reason is kept, also DIMMER and OVERPRESSURE, the last one (only a slot of 0xFF bytes is blank)
  memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
  j.add(entry(END_DIMMER, 2)); j.add(entry(END_OVERPRESSURE, 3));
  CHECK(j.read(0, e) && e.reason == END_OVERPRESSURE && e.inTenths == 3 && e.sequence == 1);
  CHECK(j.read(1, e) && e.reason == END_DIMMER && e.inTenths == 2 && e.sequence == 0 && !j.read(2, e));
  memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem)); j.add(entry(END_TARGET, 1));
  // the writes: an entry costs at most its own bytes and the position, in ONE block operation of the data flash
  EEPROM.writes = 0; EEPROM.blockOps = 0; j.add(entry(END_TARGET, 1));
  CHECK(EEPROM.writes <= (int)sizeof(JournalEntry) + 1 && EEPROM.blockOps == 1);
  EEPROM.blockOps = 0; j.setLastCal(30); CHECK(EEPROM.blockOps == 1 && j.read(0, e) && e.cal == 30);   // the weight of CAL: one byte, one operation
  j.setLastCal(30); CHECK(EEPROM.blockOps == 1);                                                      // the same weight: nothing written

  // ---- The curves: a chain of records of variable length after the entries (Journal.h), as many as fit, every sample of everything
  memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
  static uint8_t samples[CURVE_BYTES], back[CURVE_BYTES]; uint16_t n; bool w, p;
  CHECK(!j.readCurve(0, back, n) && !j.readCurve(7, back, n) && !j.readCurve(255, back, n) && j.curveCount() == 0);   // blank: none
  CHECK(JOURNAL_ADDRESS + 1 + JOURNAL_COUNT * (int)sizeof(JournalEntry) <= 1024);              // the entries are in the first block
  CHECK(CURVE_ADDRESS == 1152 && CURVE_AREA_END == 8064 && CURVE_HEAD_ADDRESS == 22);          // the map of FlashMap.h
  CHECK(CURVE_HEADER_SIZE == 6 && CURVE_BYTES == 8 * CURVE_SAMPLES);
  CHECK(curveDataBytes(60, curveFlags(false, true)) == 180 && curveDataBytes(60, curveFlags(true, true)) == 240 && curveDataBytes(60, curveFlags(false, false)) == 120);
  auto fill = [&](uint8_t seed, uint16_t bytes) { for (uint16_t i = 0; i < bytes; i++) samples[i] = (uint8_t)(seed + i * 13); };
  auto head = [&]() { return EEPROM.mem[CURVE_HEAD_ADDRESS] | (EEPROM.mem[CURVE_HEAD_ADDRESS + 1] << 8); };

  // one curve: nothing is written by beginCurve(); it goes at the start of the area; the head moves at the last step only
  fill(10, curveDataBytes(8, curveFlags(false, true))); EEPROM.blockOps = 0;
  j.beginCurve(7, samples, 8, curveFlags(false, true));
  CHECK(j.curvePending() && !j.readCurve(7, back, n) && EEPROM.blockOps == 0);
  int steps = 0;
  while (j.stepCurve()) { steps++; CHECK(head() == 0xFFFF); }
  CHECK(!j.curvePending() && steps == 1 && EEPROM.blockOps == 2);   // the record in the block 1, then the head in the block 0
  CHECK(head() == CURVE_ADDRESS);
  w = true; p = false;
  CHECK(readCurve(j, 7, back, n, &w, &p) && n == 8 && !w && p && memcmp(back, samples, curveDataBytes(8, curveFlags(false, true))) == 0);
  CHECK(!j.readCurve(8, back, n) && !j.readCurve(6, back, n) && j.curveCount() == 1);
  CHECK(!j.stepCurve());                                                                            // nothing pending: nothing done
  // the next one right after it, whatever its length
  fill(20, curveDataBytes(3, curveFlags(true, false))); j.beginCurve(8, samples, 3, curveFlags(true, false)); j.flushCurve();
  CHECK(head() == CURVE_ADDRESS + CURVE_HEADER_SIZE + curveDataBytes(8, curveFlags(false, true)));
  CHECK(readCurve(j, 8, back, n, &w, &p) && n == 3 && w && !p && j.readCurve(7, back, n) && n == 8 && j.curveCount() == 2);
  // the record first, then the head: a curve cannot be read before its head is written
  fill(30, curveDataBytes(60, curveFlags(false, true))); EEPROM.blockOps = 0; j.beginCurve(9, samples, 60, curveFlags(false, true));
  CHECK(j.stepCurve() && EEPROM.blockOps == 1 && !j.readCurve(9, back, n));
  CHECK(!j.stepCurve() && EEPROM.blockOps == 2 && j.readCurve(9, back, n) && j.curveCount() == 3);

  // A model of the chain: the records written (sequence, address, size), and what must be read back. Random lengths, flags, power cuts.
  struct Rec { uint8_t sequence; int address, size; uint8_t seed; uint16_t count; bool weighed, pressure; std::vector<uint8_t> bytes; };
  std::vector<Rec> written;   // complete ones, oldest first
  memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
  srand(3);
  int nextAddress = CURVE_ADDRESS;
  uint8_t sequence = 200;     // goes through 255 -> 0
  int maxSeen = 0;
  for (int round = 0; round < 600; round++) {
    const uint16_t count = (rand() % 4 == 0) ? (uint16_t)(1 + rand() % CURVE_SAMPLES) : (uint16_t)(40 + rand() % 60);
    const bool weighed = rand() % 3 == 0, pressure = rand() % 4 != 0;
    const int size = CURVE_HEADER_SIZE + curveDataBytes(count, curveFlags(weighed, pressure));
    const uint8_t seed = (uint8_t)rand();
    fill(seed, curveDataBytes(count, curveFlags(weighed, pressure)));
    int address = written.empty() ? CURVE_ADDRESS : nextAddress;
    if (address + size > CURVE_AREA_END) address = CURVE_ADDRESS;
    EEPROM.blockOps = 0;
    j.beginCurve(sequence, samples, count, curveFlags(weighed, pressure));
    // the blocks it touches: those of the record and the one of the head, each once
    const int first = address / 1024, last = (address + size - 1) / 1024;
    const int blocks = (last - first + 1) + (first == 0 ? 0 : 1);
    const bool cut = blocks > 1 && rand() % 8 == 0;   // (a record written in one operation cannot be cut)
    if (cut) {
      // a power cut before the end: the head has not moved, the record is not in the chain; the next one is written at the same place
      const int before = head();
      j.stepCurve();
      CHECK(head() == before);
      j.beginCurve(sequence, samples, 0);   // drops it (count 0: nothing pending)
      CHECK(!j.curvePending());
      // what was overwritten is no longer readable: drop it from the model the same way as a complete one would (below)
    } else {
      j.flushCurve();
      CHECK(EEPROM.blockOps <= blocks && head() == address);   // (fewer when a block already holds the same bytes)
      written.push_back({sequence, address, size, seed, count, weighed, pressure,
                         std::vector<uint8_t>(EEPROM.mem + address, EEPROM.mem + address + size)});
      nextAddress = address + size;
    }

    // what must be readable: from the newest back, as Journal.cpp walks (contiguous, one wrap, nothing overwritten, 256 at most)
    std::vector<const Rec *> expected;
    if (!written.empty()) {
      const Rec &newest = written.back();
      const int newestEnd = newest.address + newest.size;
      bool wrapped = false;
      for (int i = (int)written.size() - 1; i >= 0 && (int)expected.size() < 256; i--) {
        const Rec &r = written[i];
        if (!expected.empty()) {
          const Rec &newer = *expected.back();
          if (r.address + r.size != newer.address) {
            if (newer.address != CURVE_ADDRESS || r.address <= newer.address || wrapped) break;
            wrapped = true;
          }
          if (wrapped && r.address < newestEnd) break;
        }
        expected.push_back(&r);
      }
      // a record whose bytes were overwritten since by a cut write is damaged: its checksum fails (the model marks it below)
    }
    // check every sequence: found exactly when expected and intact, until a record whose header a cut write damaged (the walk may stop
    // there: older ones may be lost, but nothing wrong is ever read)
    int found = 0;
    bool headersIntact = true;
    for (const Rec *r : expected) {
      const bool ok = readCurve(j, r->sequence, back, n, &w, &p);
      fill(r->seed, curveDataBytes(r->count, curveFlags(r->weighed, r->pressure)));
      const bool intact = memcmp(EEPROM.mem + r->address, r->bytes.data(), r->size) == 0;
      headersIntact = headersIntact && memcmp(EEPROM.mem + r->address, r->bytes.data(), CURVE_HEADER_SIZE) == 0;
      if (headersIntact) CHECK(ok == intact); else CHECK(!ok || intact);
      if (ok) {
        found++;
        CHECK(n == r->count && w == r->weighed && p == r->pressure && memcmp(back, samples, curveDataBytes(n, curveFlags(w, p))) == 0);
      }
    }
    if (headersIntact) CHECK(j.curveCount() == found);
    if (found > maxSeen) maxSeen = found;
    // a sequence that is not in the chain any more is not found (the one just before the oldest expected)
    if (!expected.empty() && written.size() > expected.size()) {
      const uint8_t gone = (uint8_t)(expected.back()->sequence - 1);
      bool inChain = false;
      for (const Rec *r : expected) inChain |= r->sequence == gone;
      if (!inChain) CHECK(!j.readCurve(gone, back, n));
    }
    sequence++;
  }
  CHECK(maxSeen >= 30);   // the room of 7025 bytes holds many curves of 20..50 s
  printf("  curves held at most: %d\n", maxSeen);

  // capacity, 30 s (60 samples): In / Out + pressure 186 bytes -> 37 curves; weighed too 246 bytes -> 28
  for (int kind = 0; kind < 2; kind++) {
    memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
    for (int i = 0; i < 100; i++) { fill((uint8_t)i, curveDataBytes(60, curveFlags(kind, true))); j.beginCurve((uint8_t)i, samples, 60, curveFlags(kind, true)); j.flushCurve(); }
    const int held = j.curveCount();
    printf("  30 s curves held (%s): %d\n", kind ? "weighed, pressure" : "pressure", held);
    CHECK(held >= (kind ? 27 : 36) && held <= (kind ? 28 : 37));
    for (int age = 0; age < held; age++) CHECK(j.readCurve((uint8_t)(99 - age), back, n) && n == 60 && back[0] == (uint8_t)(99 - age));
    CHECK(!j.readCurve((uint8_t)(99 - held), back, n));
  }

  // damaged curves are not shown: a wrong sample, a wrong checksum, a wrong flag, a count that is too large or zero
  memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
  fill(1, 100); j.beginCurve(3, samples, 50); j.flushCurve();
  fill(2, 100); j.beginCurve(4, samples, 50); j.flushCurve();
  const int a3 = CURVE_ADDRESS;
  CHECK(j.readCurve(3, back, n));
  EEPROM.mem[a3 + 6 + 10] ^= 1; CHECK(!j.readCurve(3, back, n) && j.readCurve(4, back, n)); EEPROM.mem[a3 + 6 + 10] ^= 1; CHECK(j.readCurve(3, back, n));   // a sample
  EEPROM.mem[a3 + 5] ^= 0x10; CHECK(!j.readCurve(3, back, n)); EEPROM.mem[a3 + 5] ^= 0x10; CHECK(j.readCurve(3, back, n));      // the checksum
  EEPROM.mem[a3 + 2] = 1; CHECK(!j.readCurve(3, back, n)); EEPROM.mem[a3 + 2] = 0x80; CHECK(!j.readCurve(3, back, n)); EEPROM.mem[a3 + 2] = 0; CHECK(j.readCurve(3, back, n));   // flags
  EEPROM.mem[a3 + 1] = CURVE_SAMPLES + 1; CHECK(!j.readCurve(3, back, n)); EEPROM.mem[a3 + 1] = 0; CHECK(!j.readCurve(3, back, n)); EEPROM.mem[a3 + 1] = 50; CHECK(j.readCurve(3, back, n));   // the count
  // the newest damaged: the whole chain is lost (accepted), and the next curve starts again at the beginning of the area
  EEPROM.mem[a3 + 106 + 6] ^= 1; CHECK(!j.readCurve(4, back, n) && !j.readCurve(3, back, n));
  fill(5, 100); j.beginCurve(5, samples, 50); j.flushCurve(); CHECK(head() == CURVE_ADDRESS && j.readCurve(5, back, n) && j.curveCount() == 1);
  // the head pointing anywhere (the layout of an older version: slots of 363 bytes, or anything else): nothing (1 in 256 can pass)
  for (int i = CURVE_ADDRESS; i < 8192; i++) EEPROM.mem[i] = (uint8_t)(i * 7 + 3);
  { int shown = 0;
    for (int at : {0, 22, (int)CURVE_ADDRESS, (int)CURVE_ADDRESS + 363, 1024, 5000, 7999, 0xFFFF}) {
      EEPROM.mem[CURVE_HEAD_ADDRESS] = (uint8_t)at; EEPROM.mem[CURVE_HEAD_ADDRESS + 1] = (uint8_t)(at >> 8);
      for (int s = 0; s < 256; s++) shown += j.readCurve((uint8_t)s, back, n);
    }
    CHECK(shown <= 2); }
  // nothing to write (no sample), too many samples: nothing pending
  j.beginCurve(1, samples, 0); CHECK(!j.curvePending());
  j.beginCurve(1, samples, CURVE_SAMPLES + 1); CHECK(!j.curvePending());
  // the longest curve (90 s with everything: 1446 bytes) fits and is read whole
  memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
  for (int i = 0; i < 12; i++) { fill((uint8_t)(i * 5), CURVE_BYTES); j.beginCurve((uint8_t)i, samples, CURVE_SAMPLES, curveFlags(true, true, true, true, true)); j.flushCurve(); }
  CHECK(readCurve(j, 11, back, n, &w, &p) && n == CURVE_SAMPLES && w && p && memcmp(back, samples, CURVE_BYTES) == 0);
  CHECK(j.curveCount() >= 3);   // 5 would need 7230 bytes, the area has 7025
  // the setpoint flag: stored, given back, counted in the size
  {
    memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
    bool sp = false, pu = false;
    CHECK(curveDataBytes(60, curveFlags(true, true, true, true)) == 6 * 60 && curveDataBytes(60, curveFlags(false, true, false, true)) == 4 * 60);
    fill(40, curveDataBytes(20, curveFlags(true, true, true, true))); j.beginCurve(31, samples, 20, curveFlags(true, true, true, true)); j.flushCurve();
    fill(50, curveDataBytes(20, curveFlags(true, true, true, false))); j.beginCurve(32, samples, 20, curveFlags(true, true, true, false)); j.flushCurve();
    CHECK(readCurve(j, 32, back, n, &w, &p, &pu, &sp) && n == 20 && w && p && pu && !sp);
    CHECK(readCurve(j, 31, back, n, &w, &p, &pu, &sp) && n == 20 && w && p && pu && sp);
    fill(40, curveDataBytes(20, curveFlags(true, true, true, true)));
    CHECK(memcmp(back, samples, curveDataBytes(20, curveFlags(true, true, true, true))) == 0);
  }
  // the heat flag (temperature and heater, two bytes a sample): stored, given back, counted in the size
  {
    memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
    bool heat = false;
    CHECK(curveDataBytes(60, curveFlags(true, true, true, true, true)) == 8 * 60);
    fill(60, curveDataBytes(20, curveFlags(true, true, true, true, true))); j.beginCurve(33, samples, 20, curveFlags(true, true, true, true, true)); j.flushCurve();
    CHECK(readCurve(j, 33, back, n, nullptr, nullptr, nullptr, nullptr, &heat) && n == 20 && heat);
    CHECK(memcmp(back, samples, curveDataBytes(20, curveFlags(true, true, true, true, true))) == 0);
  }
  // the past coffees: the lines that lasted long enough and have a pressure, the newest first; nothing is written
  {
    memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
    uint8_t bar[CURVE_SAMPLES + 1], asked[CURVE_SAMPLES + 1]; memset(bar, 0xEE, sizeof(bar)); memset(asked, 0xEE, sizeof(asked));
    // a line of that duration and its curve, whose pressures are bar0, bar0 + 1... and the setpoints the same + 100 (askedToo)
    const auto brew = [&](uint8_t seconds, uint16_t samplesOf, bool pressure, uint8_t bar0, bool weighed = true, bool askedToo = true) {
      JournalEntry line = entry(END_TARGET, 1); line.duration = seconds;
      const uint8_t sequence = j.add(line).sequence;
      fill(3, CURVE_BYTES);
      if (pressure) for (uint16_t i = 0; i < samplesOf; i++) samples[2 * samplesOf + i] = bar0 ? (uint8_t)(bar0 + i % 50) : 0;
      for (uint16_t i = 0; i < samplesOf; i++) samples[(3 + pressure + weighed) * samplesOf + i] = (uint8_t)(100 + bar0 + i % 50);
      if (samplesOf > 0) { j.beginCurve(sequence, samples, samplesOf, curveFlags(weighed, pressure, true, askedToo, askedToo)); j.flushCurve(); }
      return sequence;
    };
    uint8_t list[JOURNAL_COUNT];
    const auto coffee = [&](uint8_t place, uint16_t samplesOf, uint8_t bar0, bool askedToo = true) {   // what is read at that place of the list
      n = 0;
      if (!j.readCoffee(list[place], e, bar, asked, n) || n != samplesOf) return false;
      for (uint16_t i = 0; i < n; i++) if (bar[i] != (uint8_t)(bar0 + i % 50) || asked[i] != (askedToo ? (uint8_t)(100 + bar0 + i % 50) : 0)) return false;
      return true;
    };
    CHECK(j.listCoffees(10, list) == 0);                        // blank
    brew(9, 20, true, 100); CHECK(j.listCoffees(10, list) == 0);   // too short
    const uint8_t first = brew(10, 66, true, 1); CHECK(j.listCoffees(10, list) == 1 && list[0] == first && coffee(0, 66, 1));   // long enough from 10 s
    brew(40, CURVE_SAMPLES, true, 60); CHECK(j.listCoffees(10, list) == 2 && coffee(0, CURVE_SAMPLES, 60) && e.duration == 40);
    CHECK(bar[CURVE_SAMPLES] == 0xEE && asked[CURVE_SAMPLES] == 0xEE);  // never past the buffers
    brew(3, 8, true, 100); brew(9, 20, true, 100);                      // the short ones are skipped
    brew(30, 60, false, 0);                                             // without a pressure
    brew(30, 60, true, 0);                                              // a transducer that gave nothing: found out when it is read
    brew(30, 0, true, 0);                                               // a line without its curve
    const int ops = EEPROM.blockOps;
    CHECK(j.listCoffees(10, list) == 3 && list[0] == (uint8_t)(first + 5));
    CHECK(!j.readCoffee(list[0], e, bar, asked, n));
    CHECK(coffee(1, CURVE_SAMPLES, 60) && e.sequence == (uint8_t)(first + 1) && coffee(2, 66, 1) && e.sequence == first && e.duration == 10);
    CHECK(!j.readCoffee((uint8_t)(first - 2), e, bar, asked, n) && !j.readCoffee((uint8_t)(first + 6), e, bar, asked, n));   // numbers the journal does not have,
    CHECK(!j.readCoffee((uint8_t)(first + 5), e, bar, asked, n) && EEPROM.blockOps == ops);                                 // and a line without its curve
    // the setpoints are after what the curve holds: not weighed, they are elsewhere; a curve of before they were kept has none
    brew(30, 50, true, 5, false); CHECK(j.listCoffees(10, list) == 4 && coffee(0, 50, 5));
    brew(30, 50, true, 9, true, false); CHECK(j.listCoffees(10, list) == 5 && coffee(0, 50, 9, false));
    // a damaged record is not shown
    for (int a = CURVE_ADDRESS; a < CURVE_AREA_END; a++) if (EEPROM.mem[a] == (uint8_t)(first + 1) && EEPROM.mem[a + 1] == CURVE_SAMPLES) { EEPROM.mem[a + 500] ^= 1; break; }
    CHECK(j.listCoffees(10, list) == 5 && !j.readCoffee(list[3], e, bar, asked, n) && coffee(4, 66, 1));
    // the lines are gone from the ring, the curves are still there: nothing says how long those lasted
    for (int i = 0; i < JOURNAL_COUNT; i++) brew(30, 0, true, 0);
    CHECK(j.curveCount() > 0 && j.listCoffees(10, list) == 0);
    // the sequence wraps at 256
    for (int i = 0; i < 199; i++) brew(30, 0, true, 0);
    brew(25, 40, true, 7); for (int i = 0; i < 6; i++) brew(2, 0, true, 0);
    CHECK(j.listCoffees(10, list) == 1 && coffee(0, 40, 7) && e.duration == 25);

    // ---- the list is made, then the journal goes on: a coffee of the list is read as it was, or refused, never another one in its place.
    // Every number is met, 255 then 0 too; the pressures tell the coffees apart.
    const auto barOf = [](uint8_t sequence) { return (uint8_t)(1 + sequence % 199); };
    int kept = 0, refused = 0, acrossWrap = 0;
    for (const uint16_t samplesOf : {(uint16_t)30, (uint16_t)CURVE_SAMPLES}) {   // short curves: the lines go first; the longest: the curves do
      memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
      uint8_t next = 0;
      const auto one = [&]() { const uint8_t bar0 = barOf(next); CHECK(brew(30, samplesOf, true, bar0) == next); next++; };
      for (int i = 0; i < 60; i++) one();
      for (int turn = 0; turn < 260; turn++) {
        const uint8_t listed = j.listCoffees(10, list);
        CHECK(listed >= 3 && list[0] == (uint8_t)(next - 1));
        uint8_t then[JOURNAL_COUNT]; memcpy(then, list, sizeof(then));
        for (int i = turn % 7; i > 0; i--) one();
        uint8_t now[JOURNAL_COUNT]; const uint8_t left = j.listCoffees(10, now);
        for (uint8_t i = 0; i < listed; i++) {
          bool still = false; for (uint8_t k = 0; k < left; k++) still = still || now[k] == then[i];
          const bool read = j.readCoffee(then[i], e, bar, asked, n);
          CHECK(read == still);
          if (read) CHECK(e.sequence == then[i] && n == samplesOf && bar[0] == barOf(then[i]) && bar[n - 1] == (uint8_t)(barOf(then[i]) + (n - 1) % 50));
          kept += read; refused += !read; acrossWrap += read && then[i] > now[0];
        }
        one();
      }
    }
    CHECK(kept > 1000 && refused > 100 && acrossWrap > 50);
    printf("  coffees read after the journal went on: %d as they were, %d refused\n", kept, refused);
  }
  // only those that went to their end, TARGET or TIMER (asked by the user 2026-12-24); the walk is the same whatever it keeps, as long as it can be: a line
  // for every place of the ring and as many curves as fit (10 s), after the longest one, which is read whole
  {
    const EndReason ends[3] = {END_USER, END_TARGET, END_TIMER};
    long reads[3] = {0, 0, 0}; uint8_t listed[3] = {0, 0, 0}, curves = 0;
    for (int end = 0; end < 3; end++) {
      memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
      const auto brew = [&](uint8_t seconds, uint16_t samplesOf) {
        JournalEntry line = entry(ends[end], 1); line.duration = seconds;
        const uint8_t sequence = j.add(line).sequence;
        fill(3, CURVE_BYTES); j.beginCurve(sequence, samples, samplesOf, curveFlags(true, true, true, true, true)); j.flushCurve();
      };
      for (int i = 0; i < JOURNAL_COUNT - 1; i++) brew(10, 20);
      brew(90, CURVE_SAMPLES);
      uint8_t list[JOURNAL_COUNT];
      curves = j.curveCount();
      const long before = EEPROM.reads; const int ops = EEPROM.blockOps;
      listed[end] = j.listCoffees(10, list); reads[end] = EEPROM.reads - before;
      CHECK(EEPROM.blockOps == ops);
    }
    CHECK(listed[0] == 0 && listed[1] == curves && listed[2] == curves && reads[0] == reads[1] && reads[0] == reads[2]);
    printf("  the list of the past coffees: %d curves looked at, %ld bytes read, kept or not\n", curves, reads[1]);
  }
  // the entries of the journal are not touched by the curves
  memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
  j.add(entry(END_TARGET, 11)); fill(0, CURVE_BYTES); j.beginCurve(0, samples, CURVE_SAMPLES); j.flushCurve();
  CHECK(j.read(0, e) && e.inTenths == 11 && !j.read(1, e));

  oneBlockPerCall();
  powerCutBetweenBlocks();
  refusedBlock();
  refusedLine();

  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails); return fails != 0;
}
