// Touch stub: the SDL layer writes the mouse position/state into these globals
// and the sketch reads them through the same API as the real CST9217.
#pragma once
#include "Arduino.h"
#include <chrono>
#include <thread>

extern volatile int g_touchX, g_touchY;
extern volatile bool g_touchDown;

class TouchDrvCST92xx {
public:
  static inline int asleepReads = 0;   // reads that would have hung for 1000 ms
  // An I2C read takes a few ms on the board. Zero here hid a clock that was read
  // before the touch and compared after it.
  static inline int readMs = 0;
  void setPins(int, int) {}
  bool begin(class FakeWire &, uint8_t, int, int) { return true; }
  void reset() {}
  void setMaxCoordinates(int, int) {}
  void setMirrorXY(bool, bool) {}
  uint8_t getPoint(int16_t *x, int16_t *y, uint8_t) {
    if (Wire.asleep) asleepReads++;
    if (readMs) std::this_thread::sleep_for(std::chrono::milliseconds(readMs));
    if (!g_touchDown) return 0;
    *x = g_touchX;
    *y = g_touchY;
    return 1;
  }
};
