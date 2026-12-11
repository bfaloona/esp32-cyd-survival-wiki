#pragma once
// XPT2046 touch for the 2.8" CYD (ESP32-2432S028R). On this board the touch chip
// has its own SPI pins (not the display bus), which TFT_eSPI's built-in touch
// can't use, so it is bit-banged here. Pins match the working ESPHome cyd-panel.
#include <Arduino.h>
#include "touchcal.h"   // the calibration values and maths

#define T28_CLK 25
#define T28_MOSI 32
#define T28_MISO 39
#define T28_CS 33
#define T28_IRQ 36
#define T28_PRESS_MIN 400   // pressure reading that counts as a touch

struct Touch28 : TouchCal {
  void begin(int width, int height) {
    w = width; h = height;
    pinMode(T28_CLK, OUTPUT); pinMode(T28_MOSI, OUTPUT);
    pinMode(T28_MISO, INPUT); pinMode(T28_CS, OUTPUT);
    pinMode(T28_IRQ, INPUT);
    digitalWrite(T28_CS, HIGH); digitalWrite(T28_CLK, LOW);
  }

  uint16_t xfer(uint8_t cmd) {
    digitalWrite(T28_CS, LOW);
    for (int i = 7; i >= 0; i--) {
      digitalWrite(T28_MOSI, (cmd >> i) & 1);
      digitalWrite(T28_CLK, HIGH); digitalWrite(T28_CLK, LOW);
    }
    uint16_t v = 0;
    for (int i = 0; i < 16; i++) {
      digitalWrite(T28_CLK, HIGH);
      v = (v << 1) | digitalRead(T28_MISO);
      digitalWrite(T28_CLK, LOW);
    }
    digitalWrite(T28_CS, HIGH);
    return (v >> 3) & 0x0FFF;
  }

  // Touch pressure from the chip itself. Some clone boards don't wire the IRQ pin, so presses
  // are detected from this instead of the interrupt line.
  int pressure() {
    int z1 = xfer(0xB0), z2 = xfer(0xC0);
    return z1 + 4095 - z2;
  }

  // Raw reading (axes as the chip reports them). Returns false when not pressed.
  bool readRaw(uint16_t &rx, uint16_t &ry) {
    if (pressure() < T28_PRESS_MIN) return false;
    uint32_t sx = 0, sy = 0;
    for (int i = 0; i < 4; i++) { sx += xfer(0xD0); sy += xfer(0x90); }
    rx = sx / 4; ry = sy / 4;
    return pressure() >= T28_PRESS_MIN && rx > 100 && ry > 100;
  }

  bool read(uint16_t &x, uint16_t &y) {
    uint16_t rx, ry;
    if (!readRaw(rx, ry)) return false;
    toScreen(rx, ry, x, y);
    return true;
  }

  bool pressed() { return pressure() >= T28_PRESS_MIN; }
};
