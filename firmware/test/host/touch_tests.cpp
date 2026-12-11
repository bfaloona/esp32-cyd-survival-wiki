// Host unit tests for firmware/src/touchcal.h: the calibration maths behind the 2.8" board's touch
// screen (touch28.h).
#include "host_check.h"
#include "touchcal.h"

struct Px { uint16_t x, y; };

static Px toScreen(const TouchCal &c, uint16_t rx, uint16_t ry) {
  Px p{0xFFFF, 0xFFFF};
  c.toScreen(rx, ry, p.x, p.y);
  return p;
}

static void scaleMapsTheRawRangeOntoTheScreen() {
  CHECK(TouchCal::scale(1000, 1000, 3000, 240, false) == 0);
  CHECK(TouchCal::scale(2000, 1000, 3000, 240, false) == 120);
  CHECK(TouchCal::scale(3000, 1000, 3000, 240, false) == 239);   // the far edge is the last pixel, not one past it
  CHECK(TouchCal::scale(1000, 1000, 3000, 240, true) == 239);
  CHECK(TouchCal::scale(3000, 1000, 3000, 240, true) == 0);
}

static void scaleClampsReadingsOutsideTheRange() {
  CHECK(TouchCal::scale(0, 1000, 3000, 240, false) == 0);
  CHECK(TouchCal::scale(4095, 1000, 3000, 240, false) == 239);
  CHECK(TouchCal::scale(0, 1000, 3000, 240, true) == 239);
  CHECK(TouchCal::scale(4095, 1000, 3000, 240, true) == 0);
}

static void defaultsCoverTheScreen() {
  TouchCal c;                                  // the built-in ranges, used until the board is calibrated
  CHECK(c.rangeOk());
  Px p = toScreen(c, 340, 280);                // raw X runs along screen Y on this panel
  CHECK(p.x == 0 && p.y == 0);
  p = toScreen(c, 3860, 3860);
  CHECK(p.x == 239 && p.y == 319);
  p = toScreen(c, 2100, 2070);
  CHECK(p.x > 110 && p.x < 130 && p.y > 150 && p.y < 170);
}

// Raw readings a panel would give for a tap at screen pixel (sx, sy), for a panel wired with the given
// axis order and directions. Raw values run from 300 to 3800 across the screen.
static void rawFor(int sx, int sy, bool swapXY, bool flipX, bool flipY, uint16_t &rx, uint16_t &ry) {
  int ax = 300 + (flipX ? 239 - sx : sx) * 3500 / 239;
  int ay = 300 + (flipY ? 319 - sy : sy) * 3500 / 319;
  rx = swapXY ? ay : ax;
  ry = swapXY ? ax : ay;
}

static void threeTapsFindEveryPanelWiring() {
  for (int wiring = 0; wiring < 8; wiring++) {
    bool swapXY = wiring & 1, flipX = wiring & 2, flipY = wiring & 4;
    TouchCal c;
    uint16_t a, b, d, e, f, g;
    rawFor(CAL_INSET, CAL_INSET, swapXY, flipX, flipY, a, b);            // top-left marker
    rawFor(239 - CAL_INSET, CAL_INSET, swapXY, flipX, flipY, d, e);      // top-right
    rawFor(CAL_INSET, 319 - CAL_INSET, swapXY, flipX, flipY, f, g);      // bottom-left
    c.setFromTaps(a, b, d, e, f, g);
    CHECK(c.swapXY == swapXY && c.flipX == flipX && c.flipY == flipY);
    CHECK(c.rangeOk());
    // A tap anywhere now lands within a few pixels of where the finger is.
    const int pts[][2] = {{0, 0}, {239, 0}, {0, 319}, {239, 319}, {120, 160}, {60, 250}};
    for (auto &pt : pts) {
      uint16_t rx, ry;
      rawFor(pt[0], pt[1], swapXY, flipX, flipY, rx, ry);
      Px p = toScreen(c, rx, ry);
      CHECK_NEAR(p.x, pt[0], 4);
      CHECK_NEAR(p.y, pt[1], 4);
    }
  }
}

static void tapsStretchTheRangeToTheScreenEdges() {
  TouchCal c;
  c.setFromTaps(1000, 1000, 1000, 3000, 3000, 1000);   // markers 32 px in from each edge
  CHECK(c.swapXY);
  CHECK(c.xMin < 1000 && c.xMax > 3000 && c.yMin < 1000 && c.yMax > 3000);
  CHECK(c.xMin == 1000 - 2000 * CAL_INSET / (240 - 2 * CAL_INSET));
  CHECK(c.yMax == 3000 + 2000 * CAL_INSET / (320 - 2 * CAL_INSET));
}

static void stretchedRangeStaysInsideTheChipRange() {
  TouchCal c;
  c.setFromTaps(100, 100, 100, 4000, 4000, 100);       // taps close to the ends of the 12-bit range
  CHECK(c.xMin == 0 && c.yMin == 0);                   // not a negative number wrapped round
  CHECK(c.xMax == 4095 && c.yMax == 4095);
}

static void collapsedRangeIsNotBelievable() {
  TouchCal c;
  c.setFromTaps(2000, 2000, 2000, 2000, 2000, 2000);   // the same spot three times
  CHECK(!c.rangeOk());
  c.xMin = 1000; c.xMax = 2499; c.yMin = 1000; c.yMax = 3000;
  CHECK(!c.rangeOk());                                 // one axis just under the smallest range
  c.xMax = 2500;
  CHECK(c.rangeOk());
  c.xMin = 3000; c.xMax = 1000;                        // saved values the wrong way round
  CHECK(!c.rangeOk());
}

static const Test TESTS[] = {
  {"touch: scale maps the raw range onto the screen", scaleMapsTheRawRangeOntoTheScreen},
  {"touch: readings outside the range are clamped", scaleClampsReadingsOutsideTheRange},
  {"touch: the built-in defaults cover the screen", defaultsCoverTheScreen},
  {"touch: three taps find every panel wiring", threeTapsFindEveryPanelWiring},
  {"touch: taps stretch the range to the screen edges", tapsStretchTheRangeToTheScreenEdges},
  {"touch: the stretched range stays inside 0..4095", stretchedRangeStaysInsideTheChipRange},
  {"touch: a collapsed range is not believable", collapsedRangeIsNotBelievable},
};

int main() { return runTests(TESTS); }
