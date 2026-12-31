#pragma once
// Just enough of the core's I2S and FreeRTOS for audio_test to compile the real
// audio.cpp. The test supplies the four functions, because the thing under test
// is WHEN the audio task gives the processor back.
#include "Arduino.h"
#define I2S_MODE_STD 0
#define I2S_DATA_BIT_WIDTH_16BIT 16
#define I2S_SLOT_MODE_STEREO 2
#define I2S_STD_SLOT_BOTH 3
#define HIGH 1
#define LOW 0
#define pdTRUE 1
#define pdMS_TO_TICKS(ms) (ms)
typedef void *QueueHandle_t;
inline void digitalWrite(int, int) {}
QueueHandle_t xQueueCreate(int len, int size);
int xQueueReceive(QueueHandle_t q, void *out, uint32_t ticks);
int xQueueSend(QueueHandle_t q, const void *in, uint32_t ticks);
void xTaskCreatePinnedToCore(void (*fn)(void *), const char *, int, void *, int, void *, int);
size_t emuI2sWrite(size_t bytes);
struct I2SClass {
  void setPins(int, int, int, int, int) {}
  bool begin(int, int, int, int, int) { return true; }
  size_t write(const uint8_t *, size_t n) { return emuI2sWrite(n); }
};
