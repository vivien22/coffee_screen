// The ring that keeps the trace of the boiler (src/bridge/TraceRing.h)
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "TraceRing.h"

static int failures = 0;
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); failures++; } } while (0)

static std::string readPiece(const TraceRing &ring, uint32_t &from, size_t room, bool &lost) {
  std::vector<char> out(room + 1, '#');
  const size_t length = ring.read(from, out.data(), room, lost);
  CHECK(length <= room && out[room] == '#');
  return std::string(out.data(), length);
}

int main() {
  // without PSRAM: nothing kept, nothing wrong
  {
    TraceRing ring;
    ring.begin(nullptr, 2048);
    ring.add("T 1", 3);
    ring.connected(5);
    uint32_t from = 0;
    bool lost = true;
    CHECK(readPiece(ring, from, 100, lost).empty() && from == 0 && !lost && ring.total() == 0);
    from = 50;
    CHECK(readPiece(ring, from, 100, lost).empty() && from == 0 && lost);
  }

  // the marker of a connection: none before the first line
  {
    char buffer[256];
    TraceRing ring;
    ring.begin(buffer, sizeof(buffer));
    ring.connected(1798000000);
    CHECK(ring.total() == 0);
    ring.add("T 1000 1", 8);
    ring.connected(1798000000);
    ring.add("T 200 1", 7);
    ring.connected(0);
    uint32_t from = 0;
    bool lost = true;
    CHECK(readPiece(ring, from, 255, lost) == "T 1000 1\n# 1798000000\nT 200 1\n# 0\n" && !lost && from == ring.total());
    CHECK(readPiece(ring, from, 255, lost).empty() && !lost && from == ring.total());
    // by pieces: whole lines only
    from = 0;
    CHECK(readPiece(ring, from, 12, lost) == "T 1000 1\n" && from == 9);
    CHECK(readPiece(ring, from, 13, lost) == "# 1798000000\n" && from == 22);
    // a position of before a restart of the bridge
    from = 5000;
    CHECK(readPiece(ring, from, 12, lost) == "T 1000 1\n" && lost && from == 9);
  }

  // Lines of every length, far more than the ring holds, in rings of several sizes: at each moment a slow reader gets the newest whole lines, in
  // their order, and a fast one every line
  for (const size_t size : {64u, 128u, 1024u}) {
    std::vector<char> buffer(size + 1, '!');
    TraceRing ring;
    ring.begin(buffer.data(), size);
    std::string all, followed;
    uint32_t follow = 0;
    for (int i = 0; i < 3000; i++) {
      const std::string line = "T " + std::to_string(i) + std::string(i * 7 % 23, 'x');
      ring.add(line.data(), line.size());
      all += line + "\n";
      CHECK(ring.total() == all.size());
      bool lost = true;
      followed += readPiece(ring, follow, 40, lost);
      CHECK(!lost && follow == all.size());

      uint32_t from = 0;
      std::string text = readPiece(ring, from, 40, lost);
      CHECK(lost == (all.size() >= size) && !text.empty());
      for (std::string more; !(more = readPiece(ring, from, 40, lost)).empty();) {
        CHECK(!lost);
        text += more;
      }
      CHECK(from == all.size() && text.size() <= all.size() && all.compare(all.size() - text.size(), text.size(), text) == 0);
      const size_t start = all.size() - text.size();
      CHECK(start == 0 || all[start - 1] == '\n');
      CHECK(start == 0 || text.size() + 40 > size);   // nothing more than the line cut is given up
      if (failures) return 1;
    }
    CHECK(followed == all && buffer[size] == '!');
  }

  // a line longer than the ring is dropped
  {
    char buffer[16];
    TraceRing ring;
    ring.begin(buffer, sizeof(buffer));
    ring.add("0123456789012345", 16);
    CHECK(ring.total() == 0);
  }

  printf("test_trace_ring: %s\n", failures ? "FAIL" : "ALL OK");
  return failures ? 1 : 0;
}
