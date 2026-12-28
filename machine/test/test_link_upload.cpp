// The files received by the network on the ESP32 (src/link): nothing is written while the machine works, a start drops an upload for good, and only
// the firmware of this machine is put in place.
#include <functional>
#include <string>
#include "TestSupport.h"
#include "src/link/UploadChecks.h"

struct FakeTarget : UploadTarget {
  FlashGate &gate;
  std::string log;                       // what was done, in order: o(pen) w(rite) c(lose) k(eep) d(rop)
  std::string kept;
  size_t room = 100000;
  const char *openWhy = nullptr, *closeWhy = nullptr, *keepWhy = nullptr;
  bool writeFails = false;
  std::function<void(char)> during;      // something happens in that call
  bool wroteClosed = false;              // a write began with the gate closed: never

  explicit FakeTarget(FlashGate &g) : gate(g) {}
  void step(char c) {
    if (c != 'd' && !gate.open()) wroteClosed = true;
    log += c;
    if (during) during(c);
  }
  const char *open(size_t &r) override { step('o'); r = room; kept.clear(); return openWhy; }
  bool write(const uint8_t *d, size_t n) override { step('w'); kept.append((const char *)d, n); return !writeFails; }
  const char *close(size_t n) override { step('c'); return n == kept.size() ? closeWhy : "length"; }
  const char *keep() override { step('k'); return keepWhy; }
  void drop() override { step('d'); }
};

static std::string image(const char *board = "xiao_s3", const char *version = "abc1234 2026-12-28 10:00") {
  std::string s(4000, '\x55');
  s[0] = (char)0xE9;
  s[12] = 9;
  s[13] = 0;
  // the texts of the check itself are in the image too, before the right ones
  s += std::string("COFFEE_BOARD=") + '\0' + "COFFEE_VERSION=" + '\0' + "COCOFFEE_BOARD=" + board + '\0' + "COFFEE_VERSION=" + version + '\0';
  return s + std::string(3000, '\x07');
}

static void send(GuardedUpload &u, const std::string &s, size_t piece = 1436) {
  u.start();
  for (size_t i = 0; i < s.size(); i += piece) u.piece((const uint8_t *)s.data() + i, min(piece, s.size() - i));
  u.end();
}

struct Rig {
  FlashGate gate;
  FakeTarget target{gate};
  FirmwareCheck check{"xiao_s3"};
  GuardedUpload upload{gate, target, check};
  Rig() { gate.set(true); }
};

static void whole() {
  Rig r;
  send(r.upload, image());
  CHECK(r.target.log == "owwwww" && r.upload.finish() == GuardedUpload::KEPT);   // in place only once the request is answered
  CHECK(r.target.log == "owwwwwck" && r.target.kept == image() && r.upload.length() == image().size());
  CHECK(std::string(r.check.version()) == "abc1234 2026-12-28 10:00");
  // the same file is not kept twice, and an empty request keeps nothing
  CHECK(r.upload.finish() == GuardedUpload::WRONG && std::string(r.upload.why()).find("no complete") == 0 && r.target.log == "owwwwwck");
  // cut anywhere, the texts are found
  for (size_t piece : {1, 7, 13, 4005, 100000}) {
    Rig p;
    send(p.upload, image(), piece);
    CHECK(p.upload.finish() == GuardedUpload::KEPT && std::string(p.check.version()) == "abc1234 2026-12-28 10:00");
  }
  Rig z;   // an empty piece writes nothing
  z.upload.start();
  z.upload.piece(nullptr, 0);
  CHECK(z.target.log == "o");
  printf("whole: ok\n");
}

static void theMachineFirst() {
  // the machine works: nothing begins
  Rig a;
  a.gate.set(false);
  send(a.upload, image());
  a.gate.set(true);   // at rest again when the answer is sent: refused all the same
  CHECK(a.upload.finish() == GuardedUpload::IN_USE && a.target.log.empty() && strstr(a.upload.why(), "in use"));

  // a start in the middle, over before the end: dropped for good at the next piece, what follows goes nowhere
  Rig b;
  const std::string s = image();
  const uint8_t *data = (const uint8_t *)s.data();
  b.upload.start();
  b.upload.piece(data, 1000);
  b.gate.set(false);
  b.upload.piece(data + 1000, 1000);
  b.gate.set(true);
  b.upload.piece(data + 2000, s.size() - 2000);
  b.upload.end();
  CHECK(b.upload.finish() == GuardedUpload::IN_USE && b.target.log == "owd");
  // and it can be sent again
  send(b.upload, s);
  CHECK(b.upload.finish() == GuardedUpload::KEPT);

  // a start at any other moment: during a write, the check, the last ones
  for (char when : {'o', 'w', 'c'}) {
    Rig c;
    c.target.during = [&](char what) { if (what == when) c.gate.set(false); };
    send(c.upload, s);
    CHECK(c.upload.finish() == GuardedUpload::IN_USE && !c.target.wroteClosed && c.target.log.back() == 'd');
    CHECK(c.target.log.find('k') == std::string::npos);
  }
  Rig d;   // between the last piece and the answer
  send(d.upload, s);
  d.gate.set(false);
  CHECK(d.upload.finish() == GuardedUpload::IN_USE && d.target.log == "owwwwwd" && !d.target.wroteClosed);
  Rig e;   // a target that stopped because of the gate says so
  e.target.openWhy = "failed";
  e.target.during = [&](char) { e.gate.set(false); };
  send(e.upload, s);
  e.gate.set(true);
  CHECK(e.upload.finish() == GuardedUpload::IN_USE);
  printf("the machine first: ok\n");
}

static bool refused(const std::string &s, const char *why, const char *log) {
  Rig r;
  send(r.upload, s);
  const bool ok = r.upload.finish() == GuardedUpload::WRONG && strstr(r.upload.why(), why) && r.target.log == log;
  if (!ok) printf("  %s: %s, %s\n", why, r.upload.why(), r.target.log.c_str());
  return ok;
}

static void wrongFiles() {
  std::string s = image();
  s[0] = 'P';
  CHECK(refused(s, "not a firmware", "od"));
  s = image();
  s[12] = 5;   // an ESP32-C3
  CHECK(refused(s, "another chip", "od"));
  s = image();
  s[13] = 1;
  CHECK(refused(s, "another chip", "od"));
  CHECK(refused(image("bridge"), "not the firmware of this machine", "owwwwwd"));
  CHECK(refused(image("xiao_s3x"), "not the firmware of this machine", "owwwwwd"));
  CHECK(refused(image("xiao_s3\x01"), "not the firmware of this machine", "owwwwwd"));
  std::string none(8000, '\x55');   // the firmware of the bridge: a valid image, for the same chip, without the text
  none[0] = (char)0xE9;
  none[12] = 9;
  none[13] = 0;
  CHECK(refused(none, "not the firmware of this machine", "owwwwwwd"));
  CHECK(refused("", "not the firmware of this machine", "od"));
  printf("wrong files: ok\n");
}

static void failures() {
  const std::string s = image();
  Rig a;
  a.target.room = 3000;
  send(a.upload, s);
  CHECK(a.upload.finish() == GuardedUpload::WRONG && !strcmp(a.upload.why(), "too big") && a.target.log == "owwd");
  Rig exact;
  exact.target.room = s.size();
  send(exact.upload, s);
  CHECK(exact.upload.finish() == GuardedUpload::KEPT);
  Rig b;
  b.target.writeFails = true;
  send(b.upload, s);
  CHECK(b.upload.finish() == GuardedUpload::WRONG && b.target.log == "owd");
  Rig c;
  c.target.closeWhy = "damaged";
  send(c.upload, s);
  CHECK(c.upload.finish() == GuardedUpload::WRONG && c.target.log == "owwwwwcd" && !strcmp(c.upload.why(), "damaged"));
  Rig k;
  k.target.keepWhy = "refused";
  send(k.upload, s);
  CHECK(k.upload.finish() == GuardedUpload::WRONG && k.target.log == "owwwwwckd");

  // the sender goes away, or sends no end: nothing is kept, not even by the next request
  Rig d;
  d.upload.start();
  d.upload.piece((const uint8_t *)s.data(), 2000);
  d.upload.cut();
  CHECK(d.target.log == "owd" && d.upload.finish() == GuardedUpload::WRONG && d.target.log == "owd");
  d.upload.start();
  d.upload.piece((const uint8_t *)s.data(), 2000);
  CHECK(d.upload.finish() == GuardedUpload::WRONG && d.target.log == "owdowd");
  d.upload.end();
  CHECK(d.upload.finish() == GuardedUpload::WRONG);
  // two files in one request: the last one, whole; the version of the first is forgotten
  Rig e;
  send(e.upload, image("xiao_s3", "first"));
  send(e.upload, image("xiao_s3", "second"));
  CHECK(e.upload.finish() == GuardedUpload::KEPT && std::string(e.check.version()) == "second");
  CHECK(e.target.log == "owwwwwdowwwwwck");
  Rig f;
  send(f.upload, image());
  send(f.upload, image("bridge"));   // the tag of the first does not serve the second
  CHECK(f.upload.finish() == GuardedUpload::WRONG);
  printf("failures: ok\n");
}

static void app() {
  FlashGate gate;
  gate.set(true);
  FakeTarget target(gate);
  AppCheck check;
  GuardedUpload upload(gate, target, check);
  for (size_t piece : {1, 2, 1436}) {
    send(upload, "PK" + std::string(5000, 'x'), piece);
    CHECK(upload.finish() == GuardedUpload::KEPT);
    send(upload, "PX" + std::string(5000, 'x'), piece);
    CHECK(upload.finish() == GuardedUpload::WRONG && !strcmp(upload.why(), "not an APK"));
  }
  printf("app: ok\n");
}

int main() {
  whole();
  theMachineFirst();
  wrongFiles();
  failures();
  app();
  printf(fails ? "%d FAILED\n" : "ALL OK\n", fails);
  return fails != 0;
}
