// Host test of the protocol of the Timemore Dot (lib/TimemoreDot/src/TimemoreDotProtocol.*): no board, no Bluetooth.
// The command frames are the ones published for the Dot (Decaid plugin, Timemore open-scale-protocol).
#include <cstdio>
#include <cstring>
#include "TimemoreDotProtocol.h"

using namespace timemore_dot;

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static bool frameIs(uint8_t frameClass, uint8_t type, const uint8_t *payload, size_t payloadLength, const uint8_t *expected, size_t expectedLength) {
  uint8_t out[MAX_FRAME_LENGTH];
  const size_t n = buildFrame(frameClass, type, payload, payloadLength, out, sizeof(out));
  return n == expectedLength && memcmp(out, expected, n) == 0;
}

// A notification frame as the Dot sends it: no CRC (00 00)
static size_t notification(uint8_t frameClass, uint8_t type, const uint8_t *payload, size_t payloadLength, uint8_t *out) {
  out[0] = MAGIC_1; out[1] = MAGIC_2; out[2] = frameClass; out[3] = type;
  out[4] = (uint8_t)(payloadLength >> 8); out[5] = (uint8_t)payloadLength;
  memcpy(out + HEADER_LENGTH, payload, payloadLength);
  out[HEADER_LENGTH + payloadLength] = 0; out[HEADER_LENGTH + payloadLength + 1] = 0;
  return HEADER_LENGTH + payloadLength + TRAILER_LENGTH;
}

int main() {
  // 1. the commands: the same bytes as the published ones (so the CRC-16 is the right one)
  { const uint8_t e[] = {0xA5, 0x5A, 0x03, 0x0D, 0x00, 0x00, 0x64, 0xD1};
    CHECK(frameIs(CLASS_COMMAND, CMD_TARE, nullptr, 0, e, sizeof(e))); }
  { const uint8_t p[] = {TIMER_START}, e[] = {0xA5, 0x5A, 0x03, 0x02, 0x00, 0x01, 0x01, 0x18, 0x67};
    CHECK(frameIs(CLASS_COMMAND, CMD_TIMER, p, 1, e, sizeof(e))); }
  { const uint8_t p[] = {TIMER_STOP}, e[] = {0xA5, 0x5A, 0x03, 0x02, 0x00, 0x01, 0x02, 0x19, 0x27};
    CHECK(frameIs(CLASS_COMMAND, CMD_TIMER, p, 1, e, sizeof(e))); }
  { const uint8_t p[] = {TIMER_RESET}, e[] = {0xA5, 0x5A, 0x03, 0x02, 0x00, 0x01, 0x03, 0xD9, 0xE6};
    CHECK(frameIs(CLASS_COMMAND, CMD_TIMER, p, 1, e, sizeof(e))); }
  { const uint8_t p[] = {0x00}, e[] = {0xA5, 0x5A, 0x03, 0x06, 0x00, 0x01, 0x00, 0xE8, 0xA7};
    CHECK(frameIs(CLASS_COMMAND, CMD_UNIT, p, 1, e, sizeof(e))); }
  { const uint8_t p[] = {0x01, 0x00}, e[] = {0xA5, 0x5A, 0x03, 0x08, 0x00, 0x02, 0x01, 0x00, 0xEB, 0x31};
    CHECK(frameIs(CLASS_COMMAND, CMD_MODE, p, 2, e, sizeof(e))); }
  { const uint8_t e[] = {0xA5, 0x5A, 0x02, 0x05, 0x00, 0x00, 0x5A, 0x51};
    CHECK(frameIs(CLASS_QUERY, QUERY_BATTERY, nullptr, 0, e, sizeof(e))); }
  // buildFrame refuses what does not fit
  { uint8_t out[8]; const uint8_t p[2] = {1, 2};
    CHECK(buildFrame(CLASS_COMMAND, CMD_MODE, p, 2, out, sizeof(out)) == 0);                  // out too small
    uint8_t big[MAX_FRAME_LENGTH + 8]; uint8_t payload[MAX_PAYLOAD_LENGTH + 1] = {0};
    CHECK(buildFrame(CLASS_COMMAND, CMD_MODE, payload, MAX_PAYLOAD_LENGTH + 1, big, sizeof(big)) == 0);   // payload too long
    CHECK(buildFrame(CLASS_COMMAND, CMD_MODE, nullptr, 2, big, sizeof(big)) == 0); }          // payload missing

  // 2. a weight report: 216.8 g, flow 1.5 g/s, timer 90 s, flags 0
  uint8_t pkt[MAX_FRAME_LENGTH];
  Frame f; FrameParser parser; WeightReport w;
  { const uint8_t p[] = {0x00, 0x00, 0x08, 0x78, 0x00, 0x0F, 0x00, 0x5A, 0x00};
    const size_t n = notification(CLASS_REPORT, REPORT_WEIGHT, p, sizeof(p), pkt);
    parser.feed(pkt, n);
    CHECK(parser.next(f) && !parser.next(f));
    CHECK(f.frameClass == CLASS_REPORT && f.type == REPORT_WEIGHT && f.payloadLength == 9 && !f.crcValid);
    CHECK(decodeWeight(f, w) && w.grams > 216.79f && w.grams < 216.81f && w.gramsPerSecond > 1.49f && w.gramsPerSecond < 1.51f);
    CHECK(w.timerSeconds == 90 && w.flags == 0 && !w.overloaded()); }
  // a negative weight (signed 32 bits): -3.4 g, negative flow -0.2 g/s
  { const uint8_t p[] = {0xFF, 0xFF, 0xFF, 0xDE, 0xFF, 0xFE, 0x00, 0x00};
    const size_t n = notification(CLASS_REPORT, REPORT_WEIGHT, p, sizeof(p), pkt);
    parser.feed(pkt, n);
    CHECK(parser.next(f) && decodeWeight(f, w) && w.grams > -3.41f && w.grams < -3.39f && w.gramsPerSecond > -0.21f && w.gramsPerSecond < -0.19f && w.flags == 0); }
  // 8 bytes of payload (no flags byte) and the same report as the answer to a query (class 0x02)
  { const uint8_t p[] = {0x00, 0x00, 0x00, 0x64, 0x00, 0x00, 0x00, 0x01};
    const size_t n = notification(CLASS_QUERY, REPORT_WEIGHT, p, sizeof(p), pkt);
    parser.feed(pkt, n);
    CHECK(parser.next(f) && decodeWeight(f, w) && w.grams > 9.99f && w.grams < 10.01f && w.timerSeconds == 1 && w.flags == 0); }
  // flags byte present
  { const uint8_t p[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01};
    const size_t n = notification(CLASS_REPORT, REPORT_WEIGHT, p, sizeof(p), pkt);
    parser.feed(pkt, n);
    CHECK(parser.next(f) && decodeWeight(f, w) && w.flags == 1 && w.overloaded()); }
  // a weight report that is too short, and a command frame: not weights
  { const uint8_t p[] = {0x00, 0x00, 0x00, 0x64};
    const size_t n = notification(CLASS_REPORT, REPORT_WEIGHT, p, sizeof(p), pkt);
    parser.feed(pkt, n);
    CHECK(parser.next(f) && !decodeWeight(f, w));
    const uint8_t q[] = {0x00, 0x00, 0x00, 0x64, 0x00, 0x00, 0x00, 0x00};
    const size_t m = notification(CLASS_COMMAND, REPORT_WEIGHT, q, sizeof(q), pkt);
    parser.feed(pkt, m);
    CHECK(parser.next(f) && !decodeWeight(f, w)); }

  // 3. a battery report: the percentage is the second byte (or the only one)
  { uint8_t pct = 0;
    const uint8_t p[] = {0x00, 0x57};
    const size_t n = notification(CLASS_REPORT, REPORT_BATTERY, p, sizeof(p), pkt);
    parser.feed(pkt, n);
    CHECK(parser.next(f) && decodeBattery(f, pct) && pct == 87);
    const uint8_t one[] = {0x32};
    parser.feed(pkt, notification(CLASS_QUERY, REPORT_BATTERY, one, 1, pkt));
    CHECK(parser.next(f) && decodeBattery(f, pct) && pct == 50);
    const uint8_t bad[] = {0x00, 0xC8};   // 200 is not a percentage
    parser.feed(pkt, notification(CLASS_REPORT, REPORT_BATTERY, bad, 2, pkt));
    pct = 7; CHECK(parser.next(f) && !decodeBattery(f, pct) && pct == 7); }

  // 4. the byte stream: a frame split across packets, two frames in one packet, garbage in front, a false start
  { const uint8_t p1[] = {0x00, 0x00, 0x00, 0x0A, 0x00, 0x00, 0x00, 0x00, 0x00};
    const uint8_t p2[] = {0x00, 0x00, 0x00, 0x14, 0x00, 0x00, 0x00, 0x00, 0x00};
    uint8_t a[MAX_FRAME_LENGTH], b[MAX_FRAME_LENGTH], both[2 * MAX_FRAME_LENGTH];
    const size_t na = notification(CLASS_REPORT, REPORT_WEIGHT, p1, sizeof(p1), a);
    const size_t nb = notification(CLASS_REPORT, REPORT_WEIGHT, p2, sizeof(p2), b);
    // split in three
    parser.reset(); parser.feed(a, 3); CHECK(!parser.next(f)); parser.feed(a + 3, 7); CHECK(!parser.next(f)); parser.feed(a + 10, na - 10);
    CHECK(parser.next(f) && decodeWeight(f, w) && w.grams > 0.99f && w.grams < 1.01f && !parser.next(f));
    // two in one packet
    memcpy(both, a, na); memcpy(both + na, b, nb); parser.feed(both, na + nb);
    CHECK(parser.next(f) && decodeWeight(f, w) && w.grams > 0.99f && w.grams < 1.01f);
    CHECK(parser.next(f) && decodeWeight(f, w) && w.grams > 1.99f && w.grams < 2.01f && !parser.next(f));
    // garbage in front, then a false start (A5 followed by something else), then a frame
    const uint8_t junk[] = {0x11, 0x22, 0xA5, 0x33, 0xA5, 0xA5, 0x5A};   // the last A5 5A is a real start only if the rest follows
    parser.reset(); parser.feed(junk, 6); parser.feed(a, na);
    CHECK(parser.next(f) && decodeWeight(f, w) && w.grams > 0.99f && w.grams < 1.01f && !parser.next(f));
    // a length that is too big is a false start: the parser moves on to the next magic byte
    uint8_t bad[] = {0xA5, 0x5A, 0x01, 0x01, 0x7F, 0xFF, 0x00, 0x00};
    parser.reset(); parser.feed(bad, sizeof(bad)); parser.feed(b, nb);
    CHECK(parser.next(f) && decodeWeight(f, w) && w.grams > 1.99f && w.grams < 2.01f && !parser.next(f));
    // more bytes than the buffer holds: no crash, the end of the stream is kept
    uint8_t flood[1000]; memset(flood, 0x11, sizeof(flood)); memcpy(flood + sizeof(flood) - na, a, na);
    parser.reset(); parser.feed(flood, sizeof(flood));
    CHECK(parser.next(f) && decodeWeight(f, w) && w.grams > 0.99f && w.grams < 1.01f);
    for (int i = 0; i < 50; i++) { parser.feed(flood, 100); while (parser.next(f)) {} }   // endless noise stays bounded
    CHECK(!parser.next(f)); }

  // 5. a frame whose CRC is right is flagged as such (the commands of the scale itself would be)
  { uint8_t out[MAX_FRAME_LENGTH]; const uint8_t p[] = {0x01};
    const size_t n = buildFrame(CLASS_COMMAND, CMD_TIMER, p, 1, out, sizeof(out));
    parser.reset(); parser.feed(out, n);
    CHECK(parser.next(f) && f.crcValid && f.frameClass == CLASS_COMMAND && f.payloadLength == 1 && f.payload[0] == 1); }

  // the unit: a report of "ounce" blocks the samples and asks for grams until the scale confirms
  { uint8_t unit = 9; UnitGuard guard;
    const uint8_t oz[] = {UNIT_OUNCE}, g[] = {UNIT_GRAM}, ok[] = {0x01}, fail[] = {0x00}, odd[] = {0x07};
    parser.reset();
    CHECK(!guard.wrongUnit() && !guard.shouldSendGram(0));
    parser.feed(pkt, notification(CLASS_REPORT, REPORT_UNIT, oz, 1, pkt));
    CHECK(parser.next(f) && decodeUnit(f, unit) && unit == UNIT_OUNCE);
    guard.onFrame(f);
    CHECK(guard.wrongUnit() && guard.shouldSendGram(5000) && !guard.shouldSendGram(5999) && guard.shouldSendGram(6000));
    parser.feed(pkt, notification(CLASS_COMMAND, CMD_UNIT, fail, 1, pkt));   // refused: still wrong
    CHECK(parser.next(f) && !decodeUnit(f, unit)); guard.onFrame(f); CHECK(guard.wrongUnit());
    parser.feed(pkt, notification(CLASS_COMMAND, CMD_UNIT, ok, 1, pkt));     // accepted
    CHECK(parser.next(f)); guard.onFrame(f); CHECK(!guard.wrongUnit() && !guard.shouldSendGram(6100));
    parser.feed(pkt, notification(CLASS_REPORT, REPORT_UNIT, oz, 1, pkt));   // changed again: asked at once
    CHECK(parser.next(f)); guard.onFrame(f); CHECK(guard.shouldSendGram(6200));
    parser.feed(pkt, notification(CLASS_REPORT, REPORT_UNIT, g, 1, pkt));    // back to gram on the scale
    CHECK(parser.next(f)); guard.onFrame(f); CHECK(!guard.wrongUnit());
    parser.feed(pkt, notification(CLASS_REPORT, REPORT_UNIT, odd, 1, pkt));  // unknown value: ignored
    CHECK(parser.next(f) && !decodeUnit(f, unit)); guard.onFrame(f); CHECK(!guard.wrongUnit()); }

  // 6. the name of the scale
  CHECK(isDotName("TIMEMORE_Dot") && isDotName("TIMEMORE_Dot_1A2B") && isDotName("timemore_dot") && isDotName("TES017") && isDotName("my tes017 scale"));
  CHECK(!isDotName("Timemore Scale") && !isDotName("") && !isDotName(nullptr) && !isDotName("Dot") && !isDotName("XTIMEMORE_Dot"));

  // 7. the name of the Basic 3 (same protocol; the rule of Beanconqueror)
  CHECK(isBasic3Name("Basic3 Link") && isBasic3Name("BASIC3") && isBasic3Name("Timemore Basic 3") && isBasic3Name("basic 3 link") &&
        isBasic3Name("TIMEMORE basic"));
  CHECK(!isBasic3Name("TIMEMORE_Dot") && !isBasic3Name("Basic") && !isBasic3Name("") && !isBasic3Name(nullptr) && !isBasic3Name("Timemore Scale"));

  // 8. a link that is open but mute
  { MuteGuard mute;
    mute.heard(1000);
    CHECK(!mute.shouldLeave(10999) && mute.shouldLeave(11000));
    CHECK(!mute.shouldLeave(11001) && !mute.shouldLeave(20999) && mute.shouldLeave(21000));   // asked again if the link stays
    mute.heard(25000);
    CHECK(!mute.shouldLeave(24999) && !mute.shouldLeave(34999) && mute.shouldLeave(35000));   // heard just after the time was read
    mute.heard(0xFFFFFF00u);
    CHECK(!mute.shouldLeave(100) && mute.shouldLeave(0xFFFFFF00u + 10000)); }                 // millis() goes back to 0

  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails != 0;
}
