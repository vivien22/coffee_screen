// The console between the web server and the main loop of the ESP32 (src/link): the line on its way, the text that comes back, where it ends, the USB
// port that must not hold it back, and what is told of the machine without the console.
#include <string.h>
#include <functional>
#include <string>
#include <thread>
#include "TestSupport.h"

static std::function<void(void *, const void *, size_t)> ringCopy;   // the copies of the ring, one thread or the other
static void copyOfRing(void *to, const void *from, size_t size) { if (ringCopy) ringCopy(to, from, size); else memcpy(to, from, size); }
#define CONSOLE_RING_COPY copyOfRing   // before ConsoleRing.h

#include "src/link/CommandAnswer.h"
#include "src/link/ConsoleTee.h"
#include "src/link/HeldServer.h"
#include "src/link/LineMailbox.h"
#include "src/link/MachineWord.h"

static std::string readAll(LineMailbox &box) {
  std::string text;
  for (int c; (c = box.read(true)) >= 0;) text += (char)c;
  return text;
}

static void mailbox() {
  LineMailbox box;
  CHECK(box.read(true) == -1 && box.taken() && !box.cancel());
  CHECK(box.post("g start") && !box.taken());
  CHECK(!box.post("g stop"));               // one at a time
  CHECK(box.read(false) == -1 && !box.taken());   // something is half typed on the USB port
  CHECK(readAll(box) == "g start\n" && box.taken());
  // given up in time: never read, not even later
  CHECK(box.post("g start") && box.cancel());
  CHECK(readAll(box).empty());
  // begun: too late, and it is read to its end whatever happens around it
  CHECK(box.post("s temp 94"));
  CHECK(box.read(true) == 's' && box.taken() && !box.cancel() && !box.post("p"));
  std::string rest;
  for (int c; (c = box.read(false)) >= 0;) rest += (char)c;
  CHECK(rest == " temp 94\n" && box.post("p") && readAll(box) == "p\n");
  // 39 characters, as the bridge
  CHECK(box.post(std::string(39, 'x').c_str()) && readAll(box).size() == 40);
  CHECK(!box.post(std::string(40, 'x').c_str()) && !box.post(""));

  // two threads: each line is read whole or never, and cancel() tells the truth
  std::atomic<bool> over{false};
  std::string seen;
  std::thread loop([&] { while (!over) seen += readAll(box); seen += readAll(box); });
  std::string expected;
  for (int i = 0; i < 20000; i++) {
    const std::string line = "line " + std::to_string(i);
    while (!box.post(line.c_str())) {}
    if (i % 3 == 0 && box.cancel()) continue;
    while (!box.taken()) {}
    expected += line + "\n";
  }
  over = true;
  loop.join();
  CHECK(seen == expected);
  printf("mailbox: ok\n");
}

static void put(ConsoleRing &ring, const std::string &text) { ring.write((const uint8_t *)text.data(), text.size()); }
static std::string get(const ConsoleRing &ring, uint32_t &from, bool &lost, size_t most = 1000) {
  char out[1000];
  const size_t length = ring.read(from, out, most, lost);
  from += (uint32_t)length;
  return std::string(out, length);
}

static void ring() {
  ConsoleRing none;
  put(none, "nothing");
  CHECK(!none.ready() && none.total() == 0);

  char memory[64];
  ConsoleRing ring;
  ring.begin(memory, sizeof(memory));
  uint32_t from = 0;
  bool lost = false;
  std::string all, back;
  for (int i = 0; i < 100; i++) {   // (its end is crossed many times)
    const std::string line = "line " + std::to_string(i) + "\n";
    put(ring, line);
    all += line;
    back += get(ring, from, lost, 3);
    back += get(ring, from, lost);
  }
  CHECK(back == all && !lost && ring.total() == all.size());
  // a reader left behind: it is told so, and goes on with the last text, whole
  from = 0;
  const std::string late = get(ring, from, lost);
  CHECK(lost && !late.empty() && all.compare(all.size() - late.size(), late.size(), late) == 0 && from == ring.total());

  // the writer never stops: what is read is never a mix of two texts
  static char big[1024];
  ConsoleRing busy;
  busy.begin(big, sizeof(big));
  std::atomic<bool> over{false};
  std::thread writer([&] { for (uint32_t i = 0; !over && i < 23u << 24; i++) { char c[8]; for (int k = 0; k < 8; k++) c[k] = (char)('a' + (i * 8 + k) % 23); busy.write((const uint8_t *)c, 8); } });
  uint32_t at = 0;   // (23: not a divisor of the size, so that a character written over is another one)
  bool mixed = false;
  char out[1024];
  for (int i = 0; i < 20000; i++) {
    if (busy.total() > 1024) at = busy.total() - 1000;   // almost all of it: the writer is about to come round
    const size_t length = busy.read(at, out, sizeof(out), lost);
    for (size_t k = 0; k < length; k++) mixed = mixed || out[k] != (char)('a' + (at + k) % 23);
    at += (uint32_t)length;
  }
  over = true;
  writer.join();
  CHECK(!mixed);
  printf("ring: ok\n");
}

// The writer stopped in the middle of its copy, the reader on the very characters it is writing over: they are refused, whatever the machine that runs the test
static void ringHalfWritten() {
  static char memory[16];
  ConsoleRing ring;
  ring.begin(memory, sizeof(memory));
  put(ring, "0123456789abcdef");
  std::atomic<int> copies{0};
  std::atomic<bool> read{false};
  std::string got;
  uint32_t from = 0;
  bool lost = false;
  std::thread reader;
  ringCopy = [&](void *to, const void *text, size_t size) {
    const bool writer = to >= (void *)memory && to < (void *)(memory + sizeof(memory));
    if (!writer) {
      memcpy(to, text, size);
      copies++;
      return;
    }
    if (size == 0) return;
    memcpy(to, text, size / 2);
    reader = std::thread([&] { char out[16]; const size_t length = ring.read(from, out, sizeof(out), lost); got.assign(out, length); read = true; });
    while (copies < 2 && !read) std::this_thread::yield();   // its first copy is refused, it makes another one; or it is taken, wrongly
    CHECK(!read);
    memcpy((char *)to + size / 2, (const char *)text + size / 2, size - size / 2);
  };
  put(ring, "WXYZ");
  reader.join();
  ringCopy = nullptr;
  CHECK(lost && !got.empty() && std::string("0123456789abcdefWXYZ").substr(20 - got.size()) == got);
  printf("ring half written: ok\n");
}

struct Usb : ConsoleDestination {
  int free = 1000;
  std::string text;
  int room() override { return free; }
  void write(const uint8_t *more, size_t size) override { text.append((const char *)more, size); }
  void flush() override {}
};

static void tee() {
  static char memory[4096];
  ConsoleRing ring;
  ring.begin(memory, sizeof(memory));
  Usb usb;
  ConsoleTee tee(usb, ring);
  consoleSetDestination(&tee);
  t = 1000;
  consolePassStart(true);
  consolePrintln("both");
  CHECK(usb.text == "both\n");
  uint32_t from = 0;
  bool lost = false;
  CHECK(get(ring, from, lost) == "both\n");
  // the reader of the USB port stalls: waited for once, then the network has everything at once
  usb.free = 0;
  stubMillisStep = 1;
  unsigned long before = t;
  consolePassStart(false);
  consolePrintln("one");
  CHECK(t - before >= ConsoleTee::STALL_MS && t - before < ConsoleTee::STALL_MS + 20 && !consoleDropped());
  before = t;
  consolePassStart(false);
  consolePrintln("two");
  CHECK(t - before < 20 && !consoleDropped());
  CHECK(get(ring, from, lost) == "one\ntwo\n" && usb.text == "both\n");
  // it reads again
  usb.free = 1000;
  consolePassStart(false);
  consolePrintln("three");
  CHECK(usb.text == "both\nthree\n" && get(ring, from, lost) == "three\n");
  stubMillisStep = 0;
  consoleSetDestination(nullptr);
  printf("tee: ok\n");
}

// The text comes in pieces cut anywhere: the answer is complete at the same place
static std::string answered(const char *line, const std::string &text, bool &complete, size_t piece = 5, size_t size = 1000) {
  static char buffer[2000];
  CommandAnswer answer(commandKind(line), buffer, size);
  uint32_t now = 5000;
  complete = false;
  for (size_t at = 0; at < text.size() && !complete; at += piece) {
    now += 10;
    const std::string part = text.substr(at, piece);
    answer.add(part.data(), part.size(), now);
    complete = answer.complete(now);
  }
  if (!complete) complete = answer.complete(now + CommandAnswer::QUIET_MS);
  return std::string(buffer, answer.length());
}

static void answers() {
  bool complete;
  for (size_t piece : {1u, 7u, 500u}) {
    CHECK(answered("j", "HELD FLOW 1\r\nJOURNAL\r\n#1 END of it\r\nEND\r\nVALVE open\r\n", complete, piece) == "HELD FLOW 1\r\nJOURNAL\r\n#1 END of it\r\nEND\r\n" && complete);
    answered("j", "JOURNAL\r\n#1\r\n", complete, piece);
    CHECK(!complete);   // cut: a list ends by its END only, however long the silence
    answered("s temp 94", "CAL x\r\nOK temp 94\r\n", complete, piece);
    CHECK(complete);
    answered("s temp 94", "NOT OK \r\n", complete, piece);
    CHECK(!complete);
    answered("s temp 94", "ERR refused", complete, piece);   // its newline has not come
    CHECK(!complete);
    answered("p", "PERF loop\r\n", complete, piece);
    CHECK(complete);
    CHECK(answered("b", "PRESSURE 0.1\r\nmore\r\n", complete, piece) == "PRESSURE 0.1\r\nmore\r\n" && complete);
  }
  answered("b", "", complete);
  CHECK(!complete);   // silence is no answer
  answered("j", "JOURNAL\n" + std::string(100, 'x') + "\nEND\n", complete, 5, 50);
  CHECK(!complete);   // longer than the memory
  CHECK(commandKind("") == 0 && commandKind("b\n") == 0 && commandKind("caf\xC3\xA9") == 0 && commandKind("g start") == 4 && commandKind("h") == 5);
  char text[100];
  CommandAnswer tail(1, text, sizeof(text));
  tail.add("#1\nEND\n", 7, 0);
  CHECK(tail.complete(0) && !tail.hasLine("JOURNAL"));   // the end of a journal sent to somebody else
  printf("answers: ok\n");
}

static void word() {
  MachineWord word;
  char line[32];
  word.heat(line, sizeof(line));
  CHECK(std::string(line) == "HEAT - 0" && !word.machineOff());
  for (float celsius : {-3.0f, 0.0f, 92.6f, 149.2f}) {
    word.set({true, true, true, celsius, true});
    word.heat(line, sizeof(line));
    CHECK(std::string(line) == "HEAT " + std::to_string(heatDegrees(celsius)) + " 1" && word.machineOff());
  }
  word.set({true, false, false, 92.6f, false});
  word.heat(line, sizeof(line));
  CHECK(std::string(line) == "HEAT - 0" && !word.machineOff());
  CHECK(!word.probeSilent());
  word.set({true, false, true, 92.6f, true, true});
  word.heat(line, sizeof(line));
  CHECK(std::string(line) == "HEAT 93 1" && word.probeSilent() && !word.machineOff());   // the last temperature known
  printf("word: ok\n");
}

// A request is no older than the last moment when the server had nothing to do
static void heldServer() {
  HeldServer held;
  const uint32_t from = 0xFFFFFF00u;
  held.idle(from);
  CHECK(!held.late(from) && !held.late(from + 1999) && held.late(from + 2000) && held.late(from + 60000));
  held.idle(from + 60000);
  CHECK(!held.late(from + 60001));
}

int main() {
  heldServer();
  mailbox();
  ring();
  ringHalfWritten();
  tee();
  answers();
  word();
  printf(fails ? "%d FAILED\n" : "ALL OK\n", fails);
  return fails != 0;
}
