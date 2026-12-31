// Sends each frame in step with the panel's own refresh.
//
// The CO5300 re-reads its memory top to bottom about 60 times a second. Writing
// a frame at an arbitrary moment lets that read pass the write part-way down, so
// one refresh shows the top of one frame and the bottom of another. Anything that
// moves is cut in two at a different height every time, which reads as flicker,
// and a battle has the two largest moving sprites in the game.
//
// The panel raises its TE pin once per refresh. Starting each write on that edge
// keeps the two from crossing, as long as a push takes less than two refreshes;
// TOUCH prints both figures.
#pragma once
#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include "pin_config.h"
#ifdef ESP32
#include <driver/spi_master.h>
#include <esp_heap_caps.h>
#endif

#define PANEL_TEARON 0x35      // CO5300: drive TE, on vertical blanking only
#define TE_WAIT_MAX_MS 25      // over one refresh at 60 Hz, then send regardless
#define TE_ALIVE_MS 50         // no edge for this long: the panel is not pulsing

static volatile uint32_t gTeCount = 0;
static volatile uint32_t gTeAt = 0;

static void IRAM_ATTR teIsr() {
  gTeAt = millis();
  gTeCount = gTeCount + 1;
}

// The library's flush converts 1024 pixels, sends them, and only then converts
// the next: 46 ms a frame, measured, which is nearly three refreshes -- so waiting
// for TE could not stop the tearing on its own. This one converts a chunk while
// DMA sends the one before it. Same bytes, same commands.
//
// It is a second device on the library's SPI bus, so the bus must be constructed
// as SHARED: otherwise the library holds it for good and this blocks forever.
#ifdef ESP32
#define PUSH_PIXELS 4096       // 8 KB, inside the library's max_transfer_sz
class PanelPush {
public:
  bool begin(int32_t hz) {
    spi_device_interface_config_t cfg = {};
    cfg.command_bits = 8;
    cfg.address_bits = 24;
    cfg.clock_speed_hz = hz;
    cfg.spics_io_num = -1;     // CS stays low across a whole frame, by hand
    cfg.flags = SPI_DEVICE_HALFDUPLEX;
    cfg.queue_size = 2;
    for (auto &b : buf) {
      b = (uint32_t *)heap_caps_aligned_alloc(16, PUSH_PIXELS * 2, MALLOC_CAP_DMA);
      if (!b) return false;
    }
    return spi_bus_add_device(SPI2_HOST, &cfg, &dev) == ESP_OK;
  }

  // The caller has already opened the address window. False = nothing was sent.
  bool send(const uint16_t *px, uint32_t n) {
    if (!dev || spi_device_acquire_bus(dev, portMAX_DELAY) != ESP_OK) return false;
    digitalWrite(LCD_CS, LOW);
    uint32_t queued = 0, done = 0;
    spi_transaction_t *r;
    while (n) {
      if (queued - done == 2) {
        spi_device_get_trans_result(dev, &r, portMAX_DELAY);
        done++;
      }
      uint32_t c = n > PUSH_PIXELS ? PUSH_PIXELS : n;
      uint32_t *out = buf[queued & 1];
      const uint32_t *in = (const uint32_t *)px;
      for (uint32_t i = 0; i < (c + 1) / 2; i++) {   // the panel wants the high byte first
        uint32_t w = in[i];
        out[i] = ((w & 0x00FF00FFu) << 8) | ((w >> 8) & 0x00FF00FFu);
      }
      spi_transaction_ext_t &t = tran[queued & 1];
      t = {};
      t.base.flags = SPI_TRANS_MODE_QIO;
      if (!queued) {
        t.base.cmd = 0x32;                           // quad write
        t.base.addr = 0x003C00;                      // memory write continue
      } else {                                       // the rest is bare pixels
        t.base.flags |= SPI_TRANS_VARIABLE_CMD | SPI_TRANS_VARIABLE_ADDR | SPI_TRANS_VARIABLE_DUMMY;
      }
      t.base.tx_buffer = out;
      t.base.length = c * 16;
      if (spi_device_queue_trans(dev, &t.base, portMAX_DELAY) != ESP_OK) break;
      queued++;
      px += c;
      n -= c;
    }
    while (done < queued) {
      spi_device_get_trans_result(dev, &r, portMAX_DELAY);
      done++;
    }
    digitalWrite(LCD_CS, HIGH);
    spi_device_release_bus(dev);
    return true;
  }

private:
  spi_device_handle_t dev = nullptr;
  uint32_t *buf[2] = { nullptr, nullptr };
  spi_transaction_ext_t tran[2];
};
static PanelPush panelPush;
#endif

struct PanelDiag {
  uint32_t frames = 0, missed = 0;       // missed = sent without an edge
  uint32_t pushSum = 0, pushMax = 0;     // the transfer alone, ms
  uint32_t te0 = 0, since = 0;           // to turn the edge count into a rate
};
static PanelDiag panelDiag;

class SyncedCanvas : public Arduino_Canvas {
public:
  SyncedCanvas(int16_t w, int16_t h, Arduino_CO5300 *p) : Arduino_Canvas(w, h, p), out(p) {}

  void flush(bool force = false) override {
    if (!waitForRefresh()) panelDiag.missed++;
    uint32_t t0 = millis();
    if (!push()) Arduino_Canvas::flush(force);
    uint32_t took = millis() - t0;
    panelDiag.frames++;
    panelDiag.pushSum += took;
    if (took > panelDiag.pushMax) panelDiag.pushMax = took;
  }

private:
  Arduino_CO5300 *out;

  bool push() {
#ifdef ESP32
    out->startWrite();
    out->writeAddrWindow(0, 0, LCD_WIDTH, LCD_HEIGHT);
    out->endWrite();
    return panelPush.send(getFramebuffer(), (uint32_t)LCD_WIDTH * LCD_HEIGHT);
#else
    return false;
#endif
  }

  // Never waits on a panel that is not pulsing: a broken TE line must cost a
  // tear, not 25 ms of every frame.
  static bool waitForRefresh() {
    uint32_t seen = gTeCount, t0 = millis();
    if (!seen || t0 - gTeAt > TE_ALIVE_MS) return false;
    while (gTeCount == seen)
      if (millis() - t0 > TE_WAIT_MAX_MS) return false;
    return true;
  }
};

// After gfx->begin(): the panel's init sequence leaves TE off.
static inline void panelSyncBegin(Arduino_DataBus *bus, int32_t hz) {
#ifdef ESP32
  if (!panelPush.begin(hz)) Serial.println("panel: fast push unavailable, using the library's");
#endif
  pinMode(LCD_TE, INPUT);
  attachInterrupt(digitalPinToInterrupt(LCD_TE), teIsr, RISING);
  bus->beginWrite();
  bus->writeC8D8(PANEL_TEARON, 0x00);
  bus->endWrite();
}
