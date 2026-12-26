// The serial console (SerialConsole.cpp) and the text of a journal entry (JournalFormat.cpp): the command j prints the journal in the
// format that tools/journal/journal_view.py reads, and nothing else is printed. The stub Serial keeps what is sent to it (Serial.out) and
// gives what a test puts in Serial.in.
#include <cstdio>
#include <cstring>
#include <cmath>
#include <string>
#include "EEPROM.h"
#include "src/core/storage/Journal.h"
#include "src/core/storage/JournalFormat.h"
#include "src/core/storage/JournalText.h"
#include "src/core/control/ExtractionController.h"   // the phases of an entry
#include "src/console/SerialConsole.h"
#include "src/hw/platform/Perf.h"
#include "src/hw/platform/MemoryUse.h"
#include "CurveFlags.h"
#include "TestSupport.h"
#include "src/hw/platform/ConsoleOut.h"
#include "src/Version.h"

extern MemoryUse stubMemory;   // what the board would measure (ArduinoStubs.cpp)

extern unsigned long watchdogKicks;   // ArduinoStubs.cpp

static JournalEntry entry(uint8_t reason, uint8_t phase, uint8_t pre, uint8_t duration, uint16_t in, uint16_t out, uint8_t loss,
                          uint16_t cupTenths, uint8_t cal, uint8_t delay100, uint8_t t0, uint8_t t1) {
  JournalEntry e; memset(&e, 0, sizeof(e));
  e.reason = reason; e.phase = phase; e.target = 60; e.preinfusion = pre; e.wait = 5; e.duration = duration;
  e.inTenths = in; e.outTenths = out; e.loss = loss; e.cupTenths = cupTenths; e.cal = cal; e.delay100 = delay100; e.tempStart = t0; e.tempEnd = t1;
  return e;
}

static std::string line(const JournalEntry &e) {
  char buffer[192];
  formatJournalEntry(e, buffer, sizeof(buffer));
  return buffer;
}

int main() {
  // ---- the text of one entry: the numbers of the extraction #4 of the R4 (the loss in whole ml: 37, shown 37.0)
  CHECK(line(entry(END_TARGET, 3, 40, 40, 1504, 541, 37, 594, 42, 39, 90, 84)) ==
        "#0 TARGET  ended in RUN  tgt 60 pre 40 wait 5 | 40 s | in 150.4 out 54.1 net 96.3 loss 37.0 cup 59.4 cal 42 | delay 0.39 | 90 -> 84 C");
  // no CAL: no "cal" in the line; a stop during the pre-infusion; a loss of exactly 30 ml; the delay keeps two digits
  CHECK(line(entry(END_USER, 1, 5, 0, 14, 0, 30, 0, 0, 5, 18, 18)) ==
        "#0 USER  ended in PRE  tgt 60 pre 5 wait 5 | 0 s | in 1.4 out 0.0 net 1.4 loss 30.0 cup 0.0 | delay 0.05 | 18 -> 18 C");
  // more water out than in (noise of the sensors): a negative net; a wait phase; the other end reasons; an unknown one
  CHECK(line(entry(END_NO_WATER, 2, 40, 12, 100, 250, 0, 0, 0, 37, 60, 65)).find("net -15.0 loss 0.0") != std::string::npos);
  CHECK(line(entry(END_NO_WATER, 2, 40, 12, 100, 250, 0, 0, 0, 37, 60, 65)).find("NO_WATER  ended in WAIT") != std::string::npos);
  CHECK(line(entry(END_MAX_TIME, 3, 0, 120, 0, 0, 0, 0, 0, 0, 0, 0)).find("MAX_TIME  ended in RUN") != std::string::npos);
  CHECK(line(entry(END_TIMER, 3, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0)).find("TIMER  ended in RUN") != std::string::npos);
  CHECK(line(entry(END_NONE, 15, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)).find("#0 ?  ended in ?") != std::string::npos);   // an unknown reason and phase: "?"
  // the overpressure safety can stop anything: its phases are named too (IDLE: nothing ran)
  CHECK(line(entry(END_OVERPRESSURE, EXTRACTION_FLUSHING, 0, 3, 0, 0, 0, 0, 0, 0, 92, 92)).find("OVERPRESSURE  ended in FLUSH") != std::string::npos);
  CHECK(line(entry(END_OVERPRESSURE, EXTRACTION_IDLE, 0, 0, 0, 0, 0, 0, 0, 0, 92, 92)).find("OVERPRESSURE  ended in IDLE") != std::string::npos);
  // a profile other than the AUTO one: its short name at the end (the AUTO one: nothing)
  {
    JournalEntry e = entry(END_TARGET, 3, 0, 30, 500, 0, 30, 36, 0, 40, 93, 92);
    e.profile = 1;
    CHECK(line(e).find("| 93 -> 92 C | profile Adaptive") != std::string::npos);
    e.profile = 0;
    CHECK(line(e).find("profile") == std::string::npos);
    // the wait, the profile and the bit of the pressure do not disturb each other
    e.wait = 9; e.profile = 7; e.pressure = 1;
    CHECK(e.wait== 9 && sizeof(JournalEntry) == 20);
    // the longest pass with the pump: said when not 0, at the very end of the line (the readers ignore what follows the fields they know)
    e.profile = 0; e.pressure = 0;
    e.slowPass = 0;  CHECK(line(e).find("pass") == std::string::npos);
    e.slowPass = 8;  CHECK(line(e).find("| pass 16 ms") != std::string::npos);
    e.slowPass = 20; CHECK(line(e).find("| pass 40 ms") != std::string::npos);
    e.slowPass = 63; CHECK(line(e).find("| pass 126 ms") != std::string::npos);
    e.profile = 4; CHECK(line(e).find("| profile ") < line(e).find("| pass 126 ms"));
    e.pressure = 1; e.wait = 9; CHECK(e.slowPass == 63 && e.wait == 9 && e.pressure == 1);   // the bits do not disturb each other
  }
  // the largest values still fit in the buffer of 160 bytes, and a small buffer cuts the line without overrunning
  {
    JournalEntry big = entry(END_NO_WATER, 2, 255, 255, 65535, 65535, 255, 255, 255, 255, 255, 255);
    big.target = 255; big.wait = 15; big.sequence = 255; big.profile = 1; big.pressure = 1;   // (with the longest short name of a profile)
    char buffer[192];   // the line of SerialConsole.cpp
    CHECK(formatJournalEntry(big, buffer, sizeof(buffer)) < sizeof(buffer) - 1);
    char small[20];
    const size_t n = formatJournalEntry(big, small, sizeof(small));
    CHECK(n == sizeof(small) - 1 && strlen(small) == n);
  }

  // ---- the console: nothing is said unless the command j is received
  Journal j;
  memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
  SerialConsole console;
  Serial.in.clear(); Serial.out.clear();
  console.update(j);
  CHECK(Serial.out.empty());
  Serial.in = "x\r\n 42";
  console.update(j);
  CHECK(Serial.out.empty() && Serial.in.empty());      // other characters are read and ignored

  // ---- the command s is a line: nothing until its newline, which may come later; its letters are not commands
  CHECK(console.takeSettingsLine() == nullptr);
  Serial.in = "s prepu";
  console.update(j);
  CHECK(console.takeSettingsLine() == nullptr && Serial.out.empty());
  Serial.in = "mp 60\r\n";
  console.update(j);
  {
    const char *line = console.takeSettingsLine();
    CHECK(line != nullptr && std::string(line) == " prepump 60");
  }
  CHECK(console.takeSettingsLine() == nullptr && Serial.out.empty());   // given once
  console.update(j);   // the \n left of \r\n
  Serial.in = "s\n";
  console.update(j);
  {
    const char *line = console.takeSettingsLine();
    CHECK(line != nullptr && std::string(line).empty());
  }
  Serial.in = "s" + std::string(60, 'x') + "\n";   // far too long: dropped
  console.update(j);
  CHECK(console.takeSettingsLine() == nullptr);
  // ... with its tail, which is not read as commands (an "o 1" would open the valve, a j would send the journal)
  Serial.in = "s flowlimit 2.5" + std::string(30, ' ') + "o 1\n";
  console.update(j);
  CHECK(console.takeSettingsLine() == nullptr && console.takeValveLine() == nullptr && Serial.out.empty());
  Serial.in = "s" + std::string(40, 'x') + "jv";   // in two pieces, the newline in the second one
  console.update(j);
  Serial.in = "pj o 1\ns volume 40\n";
  console.update(j);
  {
    const char *line = console.takeSettingsLine();
    CHECK(Serial.out.empty() && console.takeValveLine() == nullptr && line != nullptr && std::string(line) == " volume 40");
  }
  // a dropped line that never ends (noise): the console listens again a moment after its last character
  Serial.in = "s" + std::string(40, 'x');
  console.update(j);
  stubNow += 200; Serial.in = "v"; console.update(j);
  CHECK(Serial.out.empty());                                  // still the same line
  stubNow += 600; Serial.in = "v"; console.update(j);
  CHECK(Serial.out.find("VERSION") != std::string::npos);    // the bridge sends v, j and p without a newline
  Serial.in.clear(); Serial.out.clear();

  // ---- the weights of the scale ("w <grams>", sent by the phone app): never answered, the last one of a pass is given, once
  {
    float g = -1;
    CHECK(!console.takeWeight(g));
    Serial.in = "w 12.3\nw 12.5\n";
    console.update(j);
    CHECK(console.takeWeight(g) && std::fabs(g - 12.5f) < 0.001f);
    CHECK(!console.takeWeight(g));
    CHECK(Serial.out.empty() && Serial.in.empty());
    Serial.in = "w 36";                       // a line cut in two USB packets
    console.update(j);
    CHECK(!console.takeWeight(g));
    Serial.in = ",4\r\ns temp 93\n";           // a comma; a settings line right after it is still a line
    console.update(j);
    CHECK(console.takeWeight(g) && std::fabs(g - 36.4f) < 0.001f);
    const char *line = console.takeSettingsLine();
    CHECK(line != nullptr && std::string(line) == " temp 93");
    Serial.in = "w abc\n";                     // not a number: nothing
    console.update(j);
    CHECK(!console.takeWeight(g));

    // the battery of the scale: a whole percent, never answered
    uint8_t percent = 0;
    Serial.out.clear();
    Serial.in = "a 80\nw 1.0\n";
    console.update(j);
    CHECK(console.takeBattery(percent) && percent == 80 && !console.takeBattery(percent));
    CHECK(console.takeWeight(g) && Serial.out.empty());
    Serial.in = "a 101\na 8.5\na -1\na\n";
    console.update(j);
    CHECK(!console.takeBattery(percent) && Serial.out.empty());

    CHECK(SerialConsole::parseWeight("-0.7", g) && std::fabs(g + 0.7f) < 0.001f);
    CHECK(SerialConsole::parseWeight(" 120 ", g) && g == 120.0f);
    CHECK(SerialConsole::parseWeight("0.05", g) && std::fabs(g - 0.05f) < 0.001f);
    CHECK(!SerialConsole::parseWeight("", g) && !SerialConsole::parseWeight("-", g) && !SerialConsole::parseWeight("1.2x", g));
    CHECK(!SerialConsole::parseWeight(".5", g) && !SerialConsole::parseWeight("1 2", g));
    Serial.in.clear(); Serial.out.clear();
  }

  // an empty journal
  Serial.in = "j";
  console.update(j);
  CHECK(Serial.out == "JOURNAL\n(no extraction in the journal)\nEND\n");

  // two entries, the last one first; the capital letter and a newline work too; two commands give two answers
  j.add(entry(END_USER, 1, 5, 0, 14, 0, 30, 0, 0, 39, 18, 18));
  j.add(entry(END_TARGET, 3, 40, 40, 1504, 541, 37, 594, 42, 39, 90, 84));
  Serial.out.clear();
  Serial.in = "J\n";
  console.update(j);
  const std::string once = "JOURNAL\n"
    "#1 TARGET  ended in RUN  tgt 60 pre 40 wait 5 | 40 s | in 150.4 out 54.1 net 96.3 loss 37.0 cup 59.4 cal 42 | delay 0.39 | 90 -> 84 C\n"
    "#0 USER  ended in PRE  tgt 60 pre 5 wait 5 | 0 s | in 1.4 out 0.0 net 1.4 loss 30.0 cup 0.0 | delay 0.39 | 18 -> 18 C\n"
    "END\n";
  CHECK(Serial.out == once);
  Serial.out.clear();
  Serial.in = "jj";
  console.update(j);
  CHECK(Serial.out == once + once);

  // ---- the curve line, as the console prints it (SerialConsole::printCurve): the empty curve and the longest line cannot come
  // back from the journal (no curve without a sample, at most 180 samples), so they are checked here
  {
    uint8_t one[2 * 5] = {0, 0, 32, 4, 255, 0, 9, 10, 100, 1};
    Serial.out.clear();
    SerialConsole::printCurve(12, 5, one);
    CHECK(Serial.out == "CURVE #12 500 ms 5 | in 0,32,255,9,100 | out 0,4,0,10,1\n");
    // the longest line: CURVE_SAMPLES samples of 255 (In and Out), 3 digits each, no comma after the last one
    uint8_t full[CURVE_BYTES];
    memset(full, 255, sizeof(full));
    std::string list;
    for (int i = 0; i < CURVE_SAMPLES; i++) {
      list += (i ? "," : "");
      list += "255";
    }
    Serial.out.clear();
    SerialConsole::printCurve(255, CURVE_SAMPLES, full);
    CHECK(Serial.out == "CURVE #255 500 ms " + std::to_string(CURVE_SAMPLES) + " | in " + list + " | out " + list + "\n");
    // no sample: "in " and " | out " with nothing between them (two spaces before the bar)
    Serial.out.clear();
    SerialConsole::printCurve(1, 0, one);
    CHECK(Serial.out == "CURVE #1 500 ms 0 | in  | out \n");
    // the pressure (tenths of bar) after Out, the weight after it
    uint8_t extras[2 * 2 + 2 + 2] = {10, 0, 20, 1, 15, 92, 3, (uint8_t)-2};
    Serial.out.clear();
    SerialConsole::printCurve(7, 2, extras, curveFlags(true, true));
    CHECK(Serial.out == "CURVE #7 500 ms 2 | in 10,20 | out 0,1 | pressure 15,92 | weight 3,-2\n");
    Serial.out.clear();
    SerialConsole::printCurve(7, 2, extras, curveFlags(false, true));
    CHECK(Serial.out == "CURVE #7 500 ms 2 | in 10,20 | out 0,1 | pressure 15,92\n");
    // the level of the pump last
    uint8_t pumped[2 * 2 + 2 + 2 + 2] = {10, 0, 20, 1, 15, 92, 3, (uint8_t)-2, 100, 42};
    Serial.out.clear();
    SerialConsole::printCurve(7, 2, pumped, curveFlags(true, true, true));
    CHECK(Serial.out == "CURVE #7 500 ms 2 | in 10,20 | out 0,1 | pressure 15,92 | weight 3,-2 | pump 100,42\n");
    // the setpoint of the pressure after the pump (tenths of bar), and alone after the pressure when there is no weight and no pump
    uint8_t setpointed[2 * 2 + 2 + 2 + 2 + 2] = {10, 0, 20, 1, 15, 92, 3, (uint8_t)-2, 100, 42, 90, 0};
    Serial.out.clear();
    SerialConsole::printCurve(7, 2, setpointed, curveFlags(true, true, true, true));
    CHECK(Serial.out == "CURVE #7 500 ms 2 | in 10,20 | out 0,1 | pressure 15,92 | weight 3,-2 | pump 100,42 | setpoint 90,0\n");
    uint8_t onlySetpoint[2 * 2 + 2 + 2] = {10, 0, 20, 1, 15, 92, 90, 45};
    Serial.out.clear();
    SerialConsole::printCurve(7, 2, onlySetpoint, curveFlags(false, true, false, true));
    CHECK(Serial.out == "CURVE #7 500 ms 2 | in 10,20 | out 0,1 | pressure 15,92 | setpoint 90,45\n");
    // the temperature (tenths of C, 0 = no reading) then the heater (%) last
    uint8_t heated[2 * 2 + 2 + 2] = {10, 0, 20, 1, curveTemperatureByte(93.0f), 0, 0, 100};
    Serial.out.clear();
    SerialConsole::printCurve(7, 2, heated, curveFlags(false, false, false, false, true));
    CHECK(Serial.out == "CURVE #7 500 ms 2 | in 10,20 | out 0,1 | temp 930,0 | heat 0,100\n");
  }

  // ---- the curves in the answer of j: one line each after the entries, the last one first, before END
  {
    // the console: the curves of the entries, after the entries, the last one first
    uint8_t first[2 * 3] = {1, 2, 3, 4, 5, 6}, second[2 * 2] = {7, 8, 9, 10}, other[2 * 2] = {1, 1, 1, 1};
    j.beginCurve(0, first, 3); j.flushCurve();
    j.beginCurve(1, second, 2); j.flushCurve();
    j.beginCurve(9, other, 2); j.flushCurve();                 // a curve whose entry is not in the journal: not printed
    Serial.out.clear(); Serial.in = "j";
    console.update(j);
    const std::string head = once.substr(0, once.size() - 4);   // the entries, without END
    CHECK(Serial.out == head +
          "CURVE #1 500 ms 2 | in 7,9 | out 8,10\n"
          "CURVE #0 500 ms 3 | in 1,3,5 | out 2,4,6\n"
          "END\n");
    // a curve that does not match its checksum is not printed; the older ones still are (the records follow each other: #0 takes
    // 6 + 6 bytes, #1 starts after it)
    const int record1 = CURVE_ADDRESS + CURVE_HEADER_SIZE + 6;
    EEPROM.mem[record1 + CURVE_HEADER_SIZE] ^= 1;
    Serial.out.clear(); Serial.in = "j";
    console.update(j);
    CHECK(Serial.out == head + "CURVE #0 500 ms 3 | in 1,3,5 | out 2,4,6\n" "END\n");
    EEPROM.mem[record1 + CURVE_HEADER_SIZE] ^= 1;
    // the curves of every entry of the journal are looked for (not only those of the last entries): 30 more entries, #0 and #1 are
    // still printed; each curve with its own flags (#21 has the pressure, which its entry does not say)
    for (int i = 0; i < 30; i++) j.add(entry(END_USER, 1, 5, 0, 14, 0, 30, 0, 0, 39, 18, 18));
    uint8_t withPressure[2 * 2 + 2] = {7, 8, 9, 10, 15, 92};
    j.beginCurve(21, withPressure, 2, curveFlags(false, true)); j.flushCurve();
    Serial.out.clear(); Serial.in = "j";
    console.update(j);
    CHECK(Serial.out.find("CURVE #0 500 ms 3 | in 1,3,5 | out 2,4,6\n") != std::string::npos);
    CHECK(Serial.out.find("CURVE #1 500 ms 2 | in 7,9 | out 8,10\n") != std::string::npos);
    CHECK(Serial.out.find("CURVE #21 500 ms 2 | in 7,9 | out 8,10 | pressure 15,92\n") != std::string::npos);
  }

  // ---- the journal is sent piece by piece (asked by the user 2026-12-09: in one go it kept the loop ~700 ms): each pass writes what the
  // USB buffer takes, for JOURNAL_SLICE_US at most, and never waits for the host; the pieces put together are the whole answer
  {
    Serial.room = 1 << 20; Serial.out.clear(); Serial.in = "j";
    console.update(j);
    const std::string whole = Serial.out;
    CHECK(whole.rfind("END\n") == whole.size() - 4 && !console.sendingJournal());
    // a small USB buffer and a clock that moves: a few pieces per pass, many passes, the same text
    Serial.room = 7; Serial.out.clear(); Serial.in = "j"; stubMillisStep = 1;
    size_t passes = 0, longest = 0, before = 0;
    do { console.update(j); if (Serial.out.size() - before > longest) longest = Serial.out.size() - before; before = Serial.out.size(); passes++; }
    while (console.sendingJournal() && passes < 100000);
    stubMillisStep = 0;
    CHECK(Serial.out == whole && passes > 100 && longest <= 7 * 4);
    // another answer while it is sent (the line TARE of the machine): the line of the journal being written is ended first, the
    // other answer comes on a line of its own, then the journal goes on
    Serial.room = 7; Serial.out.clear(); Serial.in = "j"; stubMillisStep = 1;
    for (int i = 0; i < 40; i++) console.update(j);
    consoleStart(true); consolePrintln("TARE");
    passes = 0;
    while (console.sendingJournal() && passes++ < 100000) console.update(j);
    stubMillisStep = 0;
    const size_t tare = Serial.out.find("TARE\n");
    CHECK(tare != std::string::npos && tare > 0 && Serial.out[tare - 1] == '\n');
    std::string without = Serial.out;
    without.erase(tare, 5);
    CHECK(without == whole);
    // a host that stops reading: nothing waits for it (the pass returns at once), the rest is dropped after JOURNAL_STALL_MS without
    // a byte read; the next answer is whole again
    Serial.room = 0; Serial.out.clear(); Serial.in = "j";
    const unsigned long start = millis();
    console.update(j);
    CHECK(Serial.out.empty() && millis() - start < 100 && console.sendingJournal());
    for (int i = 0; i < 25 && console.sendingJournal(); i++) { t += 100; console.update(j); }
    CHECK(!console.sendingJournal() && Serial.out.empty());
    Serial.room = 1 << 20; Serial.in = "j";
    console.update(j);
    CHECK(Serial.out == whole);
    // the watchdog is not fed by the journal: it never keeps the loop long enough to need it
    const unsigned long kicks = watchdogKicks;
    Serial.out.clear(); Serial.in = "j";
    console.update(j);
    CHECK(watchdogKicks == kicks && Serial.out == whole);
  }

  // ---- the maker of the text alone (storage/JournalText.h), without a console: the same text; two readers, each at its own pace, do not
  // disturb each other; a piece holds the longest line of an entry
  {
    Serial.out.clear(); Serial.in = "j";
    console.update(j);
    const std::string whole = Serial.out;
    JournalText fast, slow;
    char piece[JournalText::PIECE_SIZE];
    std::string fromFast, fromSlow;
    CHECK(fast.over() && !fast.next(piece, sizeof(piece)));   // nothing before begin()
    fast.begin(j); slow.begin(j);
    CHECK(!fast.over());
    size_t longest = 0;
    bool more = true;
    for (int turn = 0; more; turn++) {
      if (fast.next(piece, sizeof(piece))) { fromFast += piece; if (strlen(piece) > longest) longest = strlen(piece); }
      if (turn % 3 == 0) { more = slow.next(piece, sizeof(piece)); if (more) fromSlow += piece; }
    }
    CHECK(fromFast == whole && fromSlow == whole && fast.over() && slow.over() && longest < sizeof(piece) - 1);
    fast.begin(j); fast.next(piece, sizeof(piece)); fast.stop();
    CHECK(fast.over() && !fast.next(piece, sizeof(piece)));
    fast.begin(j); CHECK(fast.next(piece, sizeof(piece)) && std::string(piece) == "JOURNAL\n");   // from the start again
  }

  // ---- another destination than the USB (platform/ConsoleOut.h): the journal and the answers go there, a little per pass too
  {
    struct Kept : ConsoleDestination {
      std::string text; int flushes = 0;
      int room() override { return 5; }
      void write(const uint8_t *bytes, size_t size) override { CHECK(size <= 5); text.append((const char *)bytes, size); }
      void flush() override { flushes++; }
    } kept;
    Serial.out.clear(); Serial.in = "j";
    console.update(j);
    const std::string whole = Serial.out;
    Serial.out.clear();
    consoleSetDestination(&kept);
    consoleStart(true); consolePrintln("TARE");
    CHECK(kept.text == "TARE\n");
    Serial.in = "j"; stubMillisStep = 1;
    size_t passes = 0;
    do { console.update(j); passes++; } while (console.sendingJournal() && passes < 100000);
    stubMillisStep = 0;
    CHECK(kept.text == "TARE\n" + whole && passes > 100 && kept.flushes > 0 && Serial.out.empty());
    consoleSetDestination(nullptr);
    consoleStart(true); consolePrintln("TARE");
    CHECK(Serial.out == "TARE\n" && kept.text == "TARE\n" + whole);
  }

  // ---- the wait for a reader that stalls is a budget of the PASS (platform/ConsoleOut.h): the answers of one pass share it
  {
    const unsigned long kicks = watchdogKicks;
    Serial.room = 0; Serial.out.clear();
    consolePassStart(true);
    unsigned long start = t;
    consoleStart(true); consolePrintln("FIRST");
    CHECK(t - start == CONSOLE_PASS_IDLE_MS && consoleDropped());   // the first answer of the pass spends it
    start = t;
    consoleStart(true); consolePrintln("SECOND");
    consolePrintln("THIRD");   // (a line printed without an answer of its own)
    CHECK(t == start && consoleDropped());   // the others are dropped at once

    // the pump may run: the short budget, shared the same way
    consolePassStart(false);
    start = t;
    consoleStart(false); consolePrintln("FIRST");
    consoleStart(false); consolePrintln("SECOND");
    CHECK(t - start == CONSOLE_PASS_BUSY_MS);
    // what the pass has waited counts against either budget: an answer at rest (the pump has just stopped) gets the rest of the long
    // one, and an answer with the pump on, after an idle one that waited longer than the short one, none at all
    start = t;
    consoleStart(true); consolePrintln("THIRD");
    CHECK(t - start == CONSOLE_PASS_IDLE_MS - CONSOLE_PASS_BUSY_MS);
    consolePassStart(true);
    Serial.room = -1; Serial.slowByteAt = t + 300;   // a reader that takes a byte after 300 ms, then one every 900 ms
    start = t;
    consoleStart(true); consolePrint("a");
    CHECK(t - start == 300 && Serial.out == "a" && !consoleDropped());
    start = t;
    consoleStart(false); consolePrintln("TARE");   // (as the line of a start: the pump is starting)
    CHECK(t == start && consoleDropped() && Serial.out == "a");
    // a slow reader spends the budget like one that stalls: the bytes it took, then nothing more of that pass
    consolePassStart(true);
    Serial.out.clear(); Serial.slowByteAt = 0;
    start = t;
    consoleStart(true); consolePrintln("SLOWLY"); consoleStart(true); consolePrintln("SLOWLY");
    CHECK(t - start == CONSOLE_PASS_IDLE_MS && Serial.out == "SL");

    // the next pass has its budget again, also for a line printed without an answer of its own (a calibration prints its result over
    // several passes); a buffer that takes a few bytes at a time without making anything wait costs nothing
    Serial.room = 3; Serial.out.clear();
    consolePassStart(true);
    start = t;
    consolePrintln("RESULT 1"); consoleStart(true); consolePrintln("RESULT 2");
    CHECK(t == start && Serial.out == "RESULT 1\nRESULT 2\n" && !consoleDropped());
    CHECK(watchdogKicks == kicks);   // the console never feeds the watchdog: no pass waits long enough to need it
    Serial.room = 1 << 20; Serial.out.clear();
    consolePassStart(true);
  }

  // ---- the command v: the version (src/Version.h), the text the ESP32 bridge reads
  {
    Serial.out.clear(); Serial.in = "v";
    console.update(j);
    CHECK(Serial.out.find(std::string("VERSION ") + FIRMWARE_VERSION + "\nUPTIME ") == 0);
    const unsigned long before = stubNow;
    stubNow = 90061000UL;   // 1 d 1 h 1 min 1 s
    Serial.out.clear(); Serial.in = "V\n";
    console.update(j);
    CHECK(Serial.out == std::string("VERSION ") + FIRMWARE_VERSION + "\nUPTIME 1 d 1 h 1 min 1 s (90061 s)\n");
    stubNow = before;
  }

  // ---- the command p on the board: the use of the memory on a line of its own, after TASKS (not measured here otherwise)
  {
    stubMemory = {true, 2480, 1024, 700, 2100, 8192, 6868};
    Serial.out.clear(); Serial.in = "p";
    console.update(j);
    const std::string line = "\nSTACK used 2480 B (reserved 1024) | heap 700 B (max 2100, reserved 8192) | free between 6868 B\n";
    CHECK(Serial.out.find("\nTASKS ") != std::string::npos);
    CHECK(Serial.out.size() > line.size() && Serial.out.substr(Serial.out.size() - line.size()) == line);
    stubMemory = {};
  }

  // ---- the command p: one line of the performance trace, then the maxima start again
  {
    perfTakeLine(nullptr, 0);   // nothing measured yet in this test: start from zero
    perfTakeTaskLine(nullptr, 0);
    Serial.out.clear(); Serial.in = "p";
    console.update(j);
    CHECK(Serial.out == "PERF loop avg 0.00 sd 0.00 max 0.0 ms | screen avg 0.00 sd 0.00 max 0.0 ms | flash 0 ops max 0.0 ms | pump 0 passes loop avg 0.00 sd 0.00 max 0.0 ms | pump hist ms <1:0 1-2:0 2-5:0 5-10:0 10-20:0 >=20:0\nTASKS max ms (pump on) | console 0.0 (0.0) | inputs 0.0 (0.0) | pressure 0.0 (0.0) | extraction 0.0 (0.0) | dimmer 0.0 (0.0) | recall 0.0 (0.0) | flash 0.0 (0.0) | probe 0.0 (0.0) | heater 0.0 (0.0) | show 0.0 (0.0) | screen 0.0 (0.0) | graph 0.0 (0.0) | ring 0.0 (0.0)\n");
    perfTask(TASK_DIMMER, 12345); perfEndTasks(true); perfTask(TASK_SCREEN, 57100); perfTask(TASK_GRAPH, 4200); perfTask(TASK_GRAPH, 0); perfEndTasks(false);   // the longest of each task, all and pump on
    perfRecord(PERF_LOOP_PUMP, 8200); perfRecord(PERF_LOOP_PUMP, 3000);
    perfRecord(PERF_LOOP, 12345); perfRecord(PERF_LOOP, 800); perfRecord(PERF_SCREEN, 9849);
    perfRecord(PERF_FLASH, 45050); perfRecord(PERF_FLASH, 3000); perfRecord(PERF_FLASH, 100);
    Serial.out.clear(); Serial.in = "P";
    console.update(j);
    CHECK(Serial.out == "PERF loop avg 6.57 sd 5.77 max 12.3 ms | screen avg 9.85 sd 0.00 max 9.8 ms | flash 3 ops max 45.1 ms | pump 2 passes loop avg 5.60 sd 2.60 max 8.2 ms | pump hist ms <1:0 1-2:0 2-5:1 5-10:1 10-20:0 >=20:0\nTASKS max ms (pump on) | console 0.0 (0.0) | inputs 0.0 (0.0) | pressure 0.0 (0.0) | extraction 0.0 (0.0) | dimmer 12.3 (12.3) | recall 0.0 (0.0) | flash 0.0 (0.0) | probe 0.0 (0.0) | heater 0.0 (0.0) | show 0.0 (0.0) | screen 57.1 (0.0) | graph 4.2 (0.0) | ring 0.0 (0.0)\n");
    Serial.out.clear(); Serial.in = "p";
    console.update(j);
    CHECK(Serial.out == "PERF loop avg 0.00 sd 0.00 max 0.0 ms | screen avg 0.00 sd 0.00 max 0.0 ms | flash 0 ops max 0.0 ms | pump 0 passes loop avg 0.00 sd 0.00 max 0.0 ms | pump hist ms <1:0 1-2:0 2-5:0 5-10:0 10-20:0 >=20:0\nTASKS max ms (pump on) | console 0.0 (0.0) | inputs 0.0 (0.0) | pressure 0.0 (0.0) | extraction 0.0 (0.0) | dimmer 0.0 (0.0) | recall 0.0 (0.0) | flash 0.0 (0.0) | probe 0.0 (0.0) | heater 0.0 (0.0) | show 0.0 (0.0) | screen 0.0 (0.0) | graph 0.0 (0.0) | ring 0.0 (0.0)\n");   // reset by the first one
    char small[10];
    CHECK(perfTakeLine(small, sizeof(small)) == strlen(small) && strlen(small) == sizeof(small) - 1);   // a small buffer cuts the line
  }

  // ---- the command e: the console only notes the letter (the machine prints the line of the encoder, see test_machine)
  {
    Serial.out.clear(); Serial.in = "x";
    console.update(j);
    CHECK(!console.encoderAsked());
    Serial.in = "e";
    console.update(j);
    CHECK(console.encoderAsked() && !console.encoderAsked() && Serial.out.empty());
    Serial.in = "E";
    console.update(j);
    CHECK(console.encoderAsked());
  }

  if (fails == 0) printf("test_serial_console: ALL OK\n");
  return fails ? 1 : 0;
}
