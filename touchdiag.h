// Touch latency counters: what the panel's touch path actually experienced.
//
// loop() is single-threaded, so while render() is pushing a frame nobody reads
// the touch chip. The INT line is latched by an ISR, but the chip only reports
// where the finger is NOW: a tap that starts and ends inside one frame leaves an
// interrupt with no point behind it, and the tap is simply gone. None of that is
// visible in the emulator, so it is counted here and read on the board with the
// TOUCH serial command.
//
// Plain counters, no allocation and no printing: this runs on every poll.
#pragma once
#include <stdint.h>

struct TouchDiag {
  uint32_t polls = 0;        // handleTouch() passes that got through the 50 Hz gate
  uint32_t gapMax = 0;       // longest time between two of them, ms
  uint8_t gapScreen = 0;     // and the screen that was up when it happened
  uint32_t over50 = 0, over100 = 0, over250 = 0;   // cumulative, not buckets

  uint32_t irqs = 0;         // interrupts consumed by a successful read
  uint32_t irqSum = 0, irqMax = 0;                 // INT edge -> read, ms

  uint32_t readMax = 0;      // longest single I2C read; ~1000 was issue #46
  uint32_t nacks = 0;        // the chip did not answer its address
  uint32_t dropped = 0;      // gave up after TOUCH_NACK_RETRIES of those
  uint32_t presses = 0;
  uint32_t ghosts = 0;       // INT fired, no finger there by the time we read

  uint32_t frames = 0, frameSum = 0, frameMax = 0; // render(), flush included

  void poll(uint32_t gap, uint8_t screen) {
    polls++;
    if (gap > gapMax) { gapMax = gap; gapScreen = screen; }
    if (gap > 50) over50++;
    if (gap > 100) over100++;
    if (gap > 250) over250++;
  }
  void irq(uint32_t waited) {
    irqs++;
    irqSum += waited;
    if (waited > irqMax) irqMax = waited;
  }
  void frame(uint32_t ms) {
    frames++;
    frameSum += ms;
    if (ms > frameMax) frameMax = ms;
  }
};
