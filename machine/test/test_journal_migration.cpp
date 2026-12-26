// tools/mapping/journal_migrate.py: the journal of 50 entries of 19 bytes (until 2026-12-23) becomes the one of 49 entries of 20 bytes. test/run.sh
// runs this program three times over: with --old, to write images of the data flash in the old layout; then the converter on each of
// them; then this program again, which reads what came out with the code of the firmware (storage/Journal.cpp) and compares every field.
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include "src/core/storage/Journal.h"
#include "src/core/storage/Flash.h"
#include <EEPROM.h>
#include "CurveFlags.h"
#include "TestSupport.h"

// ---- The old layout, frozen here: storage/Journal.h and Journal::add() as they were
struct __attribute__((packed)) OldEntry {
  uint8_t sequence, reason, phase, profile, flags, target, preinfusion, wait, duration;
  uint16_t inTenths, outTenths;
  uint8_t loss, cup, cal, delay100, tempStart, tempEnd;
};
static_assert(sizeof(OldEntry) == 19, "the old entry");
static const int OLD_COUNT = 50;

// The entry of the extraction k: every byte differs from its neighbours, and from an extraction to the next one
static OldEntry oldEntry(int k) {
  OldEntry e;
  e.sequence = (uint8_t)k; e.reason = 1 + k % 7; e.phase = 1 + k % 3; e.profile = k % 9; e.flags = (uint8_t)(k * 37 + 1);
  e.target = 30 + k % 40; e.preinfusion = 100 + k % 50; e.wait = 200 + k % 9; e.duration = 20 + k % 100;
  e.inTenths = 1000 + 7 * k; e.outTenths = 300 + 3 * k;
  e.loss = 61 + k % 90; e.cup = k % 5 == 0 ? 255 : k % 5 == 1 ? 0 : 25 + k % 60; e.cal = k % 4 ? 0 : 31 + k % 9;
  e.delay100 = 150 + k % 100; e.tempStart = 88 + k % 6; e.tempEnd = 81 + k % 5;
  return e;
}

static void oldAdd(int k) {
  const uint8_t kept = EEPROM.mem[24], slot = kept < OLD_COUNT ? kept : 0;
  const OldEntry e = oldEntry(k);
  memcpy(EEPROM.mem + 25 + slot * sizeof(e), &e, sizeof(e));
  EEPROM.mem[24] = (uint8_t)((slot + 1) % OLD_COUNT);
}

// ---- The images
static const struct { const char *name; int first, count; } JOURNALS[] = {   // the extractions first .. first + count - 1
  {"one", 0, 1}, {"few", 0, 7}, {"almost", 0, 48}, {"exact", 0, 49}, {"full", 0, 50}, {"turned", 0, 67}, {"wrapped", 0, 300}};

static void oldImage(int first, int count) {
  memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
  Journal j;
  for (int k = first; k < first + count; k++) {
    oldAdd(k);
    if (k % 3) {   // (an extraction without a curve now and then)
      static uint8_t samples[CURVE_BYTES];
      const uint16_t n = 40 + k % 30;
      for (int i = 0; i < CURVE_BYTES; i++) samples[i] = (uint8_t)(k * 11 + i);
      j.beginCurve((uint8_t)k, samples, n, curveFlags(k % 2, true, true, true)); j.flushCurve();   // the curves have not changed
    }
  }
  for (int a = 0; a < 22; a++) EEPROM.mem[a] = (uint8_t)(a * 7 + 3);              // the log of the restarts
  for (int a = 1005; a < 1152; a++) EEPROM.mem[a] = (uint8_t)(a * 5 + 1);         // what was learned (and the free bytes before it)
  for (int a = 8064; a < 8192; a++) EEPROM.mem[a] = (uint8_t)(a * 3 + 2);         // the settings
}

static void writeFile(const std::string &path, size_t size) {
  std::ofstream(path, std::ios::binary).write((const char *)EEPROM.mem, size);
}

static bool load(const std::string &path) {
  std::ifstream file(path, std::ios::binary);
  const std::vector<char> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  if (bytes.size() != sizeof(EEPROM.mem)) return false;
  memcpy(EEPROM.mem, bytes.data(), bytes.size());
  return true;
}

static void writeImages(const std::string &folder) {
  for (const auto &journal : JOURNALS) { oldImage(journal.first, journal.count); writeFile(folder + journal.name + ".old", 8192); }
  // to be refused
  writeFile(folder + "short.old", 8191);
  memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem)); writeFile(folder + "empty.old", 8192);
  oldImage(0, 60); EEPROM.mem[25 + 20 * 19] ^= 1; writeFile(folder + "broken.old", 8192);        // a number out of the row
  oldImage(0, 60); EEPROM.mem[24] = 50; writeFile(folder + "badslot.old", 8192);
  oldImage(0, 7); EEPROM.mem[25 + 30 * 19 + 4] = 0; writeFile(folder + "dirty.old", 8192);       // something in a slot never used
}

// ---- The entries read by the firmware
static bool same(const JournalEntry &e, const OldEntry &o) {
  uint8_t flags; memcpy(&flags, (const uint8_t *)&e + 4, 1);
  return e.sequence == o.sequence && e.reason == o.reason && e.phase == o.phase && e.profile == o.profile && flags == o.flags &&
         e.weighed == (o.flags & 1) && e.pressure == (o.flags >> 1 & 1) && e.slowPass == o.flags >> 2 &&
         e.target == o.target && e.preinfusion == o.preinfusion && e.wait == o.wait && e.duration == o.duration &&
         e.inTenths == o.inTenths && e.outTenths == o.outTenths && e.loss == o.loss && e.cupTenths == o.cup * 10 && e.cal == o.cal &&
         e.delay100 == o.delay100 && e.tempStart == o.tempStart && e.tempEnd == o.tempEnd;
}

int main(int argc, char **argv) {
  if (argc == 3 && std::string(argv[1]) == "--old") { writeImages(std::string(argv[2]) + "/"); return 0; }
  if (argc != 2) { printf("skipped: no image converted (python3)\nALL OK\n"); return 0; }
  const std::string folder = std::string(argv[1]) + "/";
  Journal j;

  for (const auto &journal : JOURNALS) {
    CHECK(load(folder + journal.name + ".old"));
    std::vector<uint8_t> old(EEPROM.mem, EEPROM.mem + sizeof(EEPROM.mem));
    static uint8_t before[256][CURVE_BYTES], after[CURVE_BYTES]; uint16_t counts[256] = {0}, n;
    for (int s = 0; s < 256; s++) if (!j.readCurve((uint8_t)s, before[s], counts[s])) counts[s] = 0;

    if (!load(folder + journal.name + ".new")) { printf("%s: not converted\n", journal.name); fails++; continue; }
    const int last = journal.first + journal.count - 1, kept = min(journal.count, (int)JOURNAL_COUNT);
    JournalEntry e;
    for (int age = 0; age < kept; age++) CHECK(j.read((uint8_t)age, e) && same(e, oldEntry(last - age)));
    CHECK(!j.read((uint8_t)kept, e));

    // everything else byte for byte: the curves (each still under the number of its entry), the restarts, the learned values, the settings
    for (int a = 0; a < 8192; a++) if ((a < 24 || a > 1004) && EEPROM.mem[a] != old[a]) { CHECK(!"a byte outside the journal"); break; }
    int curves = 0;
    for (int age = 0; age < kept; age++) {
      const uint8_t s = (uint8_t)(last - age);
      const bool there = j.readCurve(s, after, n);
      CHECK(there == (counts[s] > 0) && (!there || (n == counts[s] && memcmp(after, before[s], 2 * n) == 0)));
      curves += there;
    }
    CHECK(curves > 0 || journal.count == 1);

    // the next extraction takes the next number, and the place of the oldest entry when the ring is full
    memset(&e, 0, sizeof(e)); e.reason = END_TARGET; e.cupTenths = 364;
    CHECK(j.add(e).sequence == (uint8_t)(last + 1) && j.read(0, e) && e.cupTenths == 364);
    const int now = min(kept + 1, (int)JOURNAL_COUNT);
    for (int age = 1; age < now; age++) CHECK(j.read((uint8_t)age, e) && same(e, oldEntry(last + 1 - age)));
    CHECK(!j.read((uint8_t)now, e));
  }

  // refused, and nothing written: another size, no entry, not the old layout; and an image converted already (run.sh gives full.new again)
  for (const char *name : {"short", "empty", "broken", "badslot", "dirty", "again"}) {
    std::ifstream said(folder + name + ".txt"); std::string text; std::getline(said, text);
    if (std::ifstream(folder + name + ".new").good() || text.find("REFUSED") != 0) { printf("%s: %s\n", name, text.c_str()); fails++; }
  }
  { std::ifstream said(folder + "again.txt"); std::string text; std::getline(said, text); CHECK(text.find("already converted") != std::string::npos); }

  if (fails == 0) printf("ALL OK\n");
  return fails ? 1 : 0;
}
