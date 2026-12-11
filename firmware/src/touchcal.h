// Touch calibration maths for the 2.8" CYD, with no Arduino or pin code, so it also builds for the host
// tests (firmware/test/host). touch28.h reads the chip and uses this to turn raw readings into pixels.
#pragma once
#include <stdint.h>
#include <stdlib.h>

#define CAL_INSET 32   // calibration markers sit this far in from the edges (panel corners are hard to reach)
#define CAL_MIN_RANGE 1500   // a calibration with a smaller raw range on either axis is not believable

struct TouchCal {
  // Calibration: which raw axis is screen X, direction flags, raw range per axis.
  bool swapXY = true;
  bool flipX = false, flipY = false;
  uint16_t xMin = 280, xMax = 3860, yMin = 340, yMax = 3860;   // raw ranges of the screen X / Y axes
  int w = 240, h = 320;

  static int scale(int v, int lo, int hi, int span, bool flip) {
    long p = (long)(v - lo) * span / (hi - lo);
    if (p < 0) p = 0;
    if (p >= span) p = span - 1;
    return flip ? span - 1 - p : p;
  }

  // Raw reading (axes as the chip reports them) -> screen pixel
  void toScreen(uint16_t rx, uint16_t ry, uint16_t &x, uint16_t &y) const {
    uint16_t ax = swapXY ? ry : rx, ay = swapXY ? rx : ry;
    x = scale(ax, xMin, xMax, w, flipX);
    y = scale(ay, yMin, yMax, h, flipY);
  }

  bool rangeOk() const {
    return xMax > xMin && yMax > yMin && xMax - xMin >= CAL_MIN_RANGE && yMax - yMin >= CAL_MIN_RANGE;
  }

  // Work out axis order and direction from three taps: top-left, top-right, bottom-left.
  void setFromTaps(uint16_t tlx, uint16_t tly, uint16_t trx, uint16_t try_, uint16_t blx, uint16_t bly) {
    swapXY = abs((int)try_ - (int)tly) > abs((int)trx - (int)tlx);   // raw Y moves along screen X
    uint16_t tlA = swapXY ? tly : tlx, trA = swapXY ? try_ : trx;
    uint16_t tlB = swapXY ? tlx : tly, blB = swapXY ? blx : bly;
    flipX = trA < tlA; flipY = blB < tlB;
    xMin = tlA < trA ? tlA : trA; xMax = tlA > trA ? tlA : trA;
    yMin = tlB < blB ? tlB : blB; yMax = tlB > blB ? tlB : blB;
    // Taps were CAL_INSET px in from the edges, so stretch the range to the full screen.
    int ex = (xMax - xMin) * CAL_INSET / (w - 2 * CAL_INSET), ey = (yMax - yMin) * CAL_INSET / (h - 2 * CAL_INSET);
    xMin = (int)xMin - ex > 0 ? (int)xMin - ex : 0; xMax = (int)xMax + ex < 4095 ? (int)xMax + ex : 4095;
    yMin = (int)yMin - ey > 0 ? (int)yMin - ey : 0; yMax = (int)yMax + ey < 4095 ? (int)yMax + ey : 4095;
  }
};
