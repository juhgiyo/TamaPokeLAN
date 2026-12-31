// Leaving a battle restarted the board. Stopping the music in the middle of a
// note left the audio task looping without ever waiting, which starves core 0's
// idle task until the watchdog fires five seconds later -- on whatever screen the
// player had reached by then. This drives the REAL audio.cpp, which no other
// suite links, on a clock that only moves when the task blocks.
#include "Arduino.h"
#include "Preferences.h"
uint32_t g_seed = 1;
FakeSerial Serial; FakeESP ESP; FakeWire Wire;
volatile int g_touchX = 0, g_touchY = 0;
volatile bool g_touchDown = false;
bool wasPressed = false;
static uint32_t nowMs = 0;
uint32_t millis() { return nowMs; }
void FakeESP::restart() { exit(0); }
int FakeSerial::available() { return 0; }
String FakeSerial::readStringUntil(char) { return String(""); }
#ifndef AUDIO_SRC
#define AUDIO_SRC "../../../audio.cpp"
#endif
#include AUDIO_SRC
#include <cstdio>
#include <deque>

struct Stop {};                       // unwinds the task's endless loop
static std::deque<uint8_t> q;
static uint32_t stopAt = 0, spins = 0;
static bool spun = false;
static uint64_t written = 0;          // bytes sent to the codec
static uint32_t frac = 0;

static void advance(uint32_t ms) {
  nowMs += ms;
  if (ms) spins = 0;
  if (nowMs >= stopAt) throw Stop();
}
QueueHandle_t xQueueCreate(int, int) { return (void *)1; }
int xQueueSend(QueueHandle_t, const void *in, uint32_t) { q.push_back(*(const uint8_t *)in); return pdTRUE; }
int xQueueReceive(QueueHandle_t, void *out, uint32_t ticks) {
  if (++spins > 1000) { spun = true; throw Stop(); }   // a thousand passes, no time spent
  if (!q.empty()) { *(uint8_t *)out = q.front(); q.pop_front(); return pdTRUE; }
  advance(ticks);
  return 0;
}
void xTaskCreatePinnedToCore(void (*)(void *), const char *, int, void *, int, void *, int) {}
size_t emuI2sWrite(size_t n) {
  written += n;
  frac += n;                          // 16 kHz, stereo, 16-bit = 64 bytes a ms
  uint32_t ms = frac / 64;
  frac %= 64;
  advance(ms);
  return n;
}

static void runFor(uint32_t ms) {
  stopAt = nowMs + ms;
  spins = 0;
  try { audioTask(nullptr); } catch (Stop &) {}
}
static int bad = 0;
static void check(bool ok, const char *what) {
  printf("  %-58s %s\n", what, ok ? "ok" : "FAIL");
  if (!ok) bad++;
}

int main() {
  gReady = true; gOn = true; gQ = xQueueCreate(8, 1);

  // Stop the music at every point across two seconds of the battle theme. Each
  // pass re-enters the task, but the synth's half-played note is a global and
  // carries over, exactly as it does when gMusic changes under a running task.
  int hung = 0, midNote = 0, noisy = 0;
  for (uint32_t at = 20; at < 2000; at += 20) {
    gSyn.allOff();
    audioMusic(MUS_BATTLE);
    runFor(at);
    if (gSyn.busy()) midNote++;
    audioMusic(MUS_NONE);
    spun = false;
    runFor(100);
    uint64_t w = written;
    runFor(6000);                     // longer than the 5 s watchdog
    if (spun) hung++;
    if (written != w) noisy++;
  }
  printf("  stopped mid-note %d times, hung %d\n", midNote, hung);
  check(midNote > 50, "the music really was stopped mid-note");
  check(hung == 0, "the task never stops yielding");
  check(noisy == 0, "and nothing is played after the stop");

  // the companions: both kinds of sound still come out
  uint64_t w = written;
  audioMusic(MUS_BATTLE);
  runFor(1000);
  check(written - w > 50000, "music plays");
  audioMusic(MUS_NONE);
  runFor(200);
  w = written;
  sfxPlay(SFX_TAP);
  runFor(500);
  check(written - w >= 35 * 64, "an effect plays in full after the music stops");
  check(!spun, "and the task still yields afterwards");

  spun = false;
  audioMusic(MUS_BATTLE);
  runFor(500);
  gOn = false;                        // the SND switch, mid-tune
  runFor(6000);
  check(!spun, "switching sound off mid-tune does not hang either");

  printf(bad ? "audio_test: %d FAILED\n" : "audio_test: ok\n", bad);
  return bad ? 1 : 0;
}
