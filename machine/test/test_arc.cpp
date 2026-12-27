// The progress arc (drawArc / eraseArc of Display.cpp, see ARC_SEGMENTS in Config.h): a ring along the edge of the screen, clockwise
// from 12 o'clock. Checked: the ring stays between its two radii, each segment is where its angle says, the cuts do not matter (the whole
// ring at once = the ring in pieces), the whole ring is full, and eraseArc() gives back the clear screen.
#include <cstdio>
#include <cmath>
#include <vector>
#include "src/common/config/Config.h"
#include "src/user/display/Display.h"
#include "src/user/display/Layout.h"
#include "TestSupport.h"
#include "Adafruit_GFX.h"   // screenTraffic()

uint16_t frameBuffer[240 * 240];

typedef std::vector<uint16_t> Picture;

// A part of the ring, and the whole faint circle, through drawArc()
static void drawArcSegments(int first, int last, ArcLook look = ARC_LIT) {
  ArcLook looks[ARC_SEGMENTS];
  for (int i = 0; i < ARC_SEGMENTS; i++) looks[i] = i >= first && i < last ? look : ARC_KEEP;
  drawArc(looks);
}
static void drawArcTrack() { drawArcSegments(0, ARC_SEGMENTS, ARC_FAINT); }

static Picture snapshot() { return Picture(frameBuffer, frameBuffer + 240 * 240); }

static const double PI_ = 3.14159265358979;

// The angle of a pixel from 12 o'clock, clockwise, in degrees
static double angleOf(int x, int y) {
  double a = atan2(x + 0.5 - 120.0, -(y + 0.5 - 120.0)) * 180.0 / PI_;
  return a < 0 ? a + 360.0 : a;
}

int main() {
  beginDisplay();
  // the body of the ring: the icon color (ARC_BRIGHTNESS_PERCENT = 100) over the background (the most frequent color of a part of the ring)
  drawArcSegments(0, 8);
  uint16_t arcBody = 0;
  {
    int best = 0;
    for (int i = 0; i < 240 * 240; i++) {
      if (frameBuffer[i] == COLOR_BG) continue;
      int n = 0;
      for (int j = i; j < 240 * 240; j++) if (frameBuffer[j] == frameBuffer[i]) n++;
      if (n > best) { best = n; arcBody = frameBuffer[i]; }
    }
  }
  CHECK(arcBody == COLOR_ICON);   // the color of the icons
  eraseArc();
  const Picture clear = snapshot();

  // The looks of a part: faint in pieces is the faint circle, a part drawn again takes its new look
  // whatever it had, and the whole ring in the look of the background leaves nothing
  drawArcTrack();
  const Picture faint = snapshot();
  drawArcSegments(0, ARC_SEGMENTS);
  const Picture lit = snapshot();
  drawArcSegments(0, 100, ARC_FAINT); drawArcSegments(100, ARC_SEGMENTS, ARC_FAINT);
  CHECK(snapshot() == faint && faint != lit && faint != clear);
  drawArcSegments(0, ARC_SEGMENTS); CHECK(snapshot() == lit);
  drawArcSegments(0, ARC_SEGMENTS, ARC_OFF); CHECK(snapshot() == clear);

  // Mixed looks in one drawing = each part alone; the segments to keep are not touched; one burst whatever the parts
  {
    ArcLook looks[ARC_SEGMENTS];
    drawArcTrack();
    for (int i = 0; i < ARC_SEGMENTS; i++) looks[i] = (ArcLook)(i * 7 / 5 % 4);
    screenTraffic() = ScreenTraffic();
    drawArc(looks);
    CHECK(screenTraffic().bursts == 1);
    const Picture mixed = snapshot();
    drawArcTrack();
    for (int i = 0; i < ARC_SEGMENTS; i++) if (looks[i] != ARC_KEEP) drawArcSegments(i, i + 1, looks[i]);
    CHECK(snapshot() == mixed && mixed != faint);
    eraseArc();
  }

  // 1. A part of the ring: only ring pixels, only in the angles of the segments
  drawArcSegments(0, ARC_SEGMENTS / 4);   // from 12 o'clock to 3 o'clock
  const Picture quarter = snapshot();
  int ink = 0, outside = 0, wrongAngle = 0, full = 0;
  for (int y = 0; y < 240; y++) {
    for (int x = 0; x < 240; x++) {
      if (quarter[y * 240 + x] == clear[y * 240 + x]) continue;
      ink++;
      const double r = hypot(x + 0.5 - 120.0, y + 0.5 - 120.0);
      if (r < ARC_OUTER_RADIUS - ARC_WIDTH - 0.6 || r > ARC_OUTER_RADIUS + 0.6) outside++;
      if (angleOf(x, y) >= 90.0) wrongAngle++;
      if (quarter[y * 240 + x] == arcBody) full++;
    }
  }
  CHECK(ink > 1200 && ink < 1800);  // a quarter of a ring of 8 px: about 2 pi 116 / 4 x 8 = 1460 pixels
  CHECK(outside == 0);
  CHECK(wrongAngle == 0);
  CHECK(full > ink / 2);            // most of the pixels are of the full color, the edges are blended

  // 2. The cuts do not matter: 0..60 at once = 0..17, then 17..40, then 40..60
  eraseArc();
  CHECK(snapshot() == clear);
  drawArcSegments(0, 60);
  const Picture whole = snapshot();
  eraseArc();
  drawArcSegments(0, 17); drawArcSegments(17, 40); drawArcSegments(40, 60);
  CHECK(snapshot() == whole);
  eraseArc();
  CHECK(snapshot() == clear);

  // 3. The whole ring is closed: no gap between the last segment and the first, and the same pixels as in pieces
  drawArcSegments(0, ARC_SEGMENTS);
  const Picture ring = snapshot();
  int gaps = 0;
  for (int a = 0; a < 360; a++) {   // along the middle of the ring, every degree
    const double r = ARC_OUTER_RADIUS - ARC_WIDTH / 2;
    const int x = (int)floor(120.0 + r * sin(a * PI_ / 180.0)), y = (int)floor(120.0 - r * cos(a * PI_ / 180.0));
    if (ring[y * 240 + x] != arcBody) gaps++;
  }
  CHECK(gaps == 0);
  eraseArc();
  CHECK(snapshot() == clear);

  // 3b. The faint circle under the arc: the pixels of the whole ring, none of them of the color of the arc; the arc is drawn over it as
  // over the clear screen, and it is erased with it
  drawArcTrack();
  const Picture track = snapshot();
  int trackPixels = 0, different = 0;
  for (int i = 0; i < 240 * 240; i++) {
    if (track[i] != clear[i]) { trackPixels++; if (ring[i] == clear[i] || track[i] == ring[i]) different++; }
  }
  CHECK(trackPixels > 4000 && different == 0);
  drawArcSegments(0, ARC_SEGMENTS);
  CHECK(snapshot() == ring);
  eraseArc();
  CHECK(snapshot() == clear);

  // 4. The text of the screen is not touched by the erase of the ring (the screen is drawn, then the ring comes and goes)
  drawIcons(); drawDrop(true, DROP_EMPTY, 0);
  drawTemperature(92.4, TEXT_SIZE_SMALL);
  drawVolume(26, TEXT_SIZE_LARGE, PHASE_TAG_NONE, true);
  const Picture screen = snapshot();
  drawArcSegments(0, ARC_SEGMENTS);
  eraseArc();
  CHECK(snapshot() == screen);

  // 5. The tags of the duration field stay inside the ring ("WARM" is the widest): drawn whole and by the blinking, nothing in it
  {
    const PhaseTag tags[] = {PHASE_TAG_FLUSH, PHASE_TAG_WARM, PHASE_TAG_PREINFUSION_WAIT};
    for (unsigned t = 0; t < sizeof(tags) / sizeof(tags[0]); t++) {
      for (int whole = 0; whole < 2; whole++) {
        clearScreen();
        if (whole) drawDuration(38, TEXT_SIZE_LARGE, tags[t], true, 255);
        else       drawPhaseTag(tags[t], true);
        int inRing = 0;
        for (int y = 0; y < 240; y++)
          for (int x = 0; x < 240; x++)
            if (frameBuffer[y * 240 + x] != COLOR_BG && hypot(x + 0.5 - 120.0, y + 0.5 - 120.0) > ARC_OUTER_RADIUS - ARC_WIDTH - 0.5) inRing++;
        CHECK(inRing == 0);
      }
    }
  }

  CHECK(unfinishedWindows() == 0);
  if (fails == 0) printf("test_arc: ALL OK\n");
  return fails ? 1 : 0;
}
