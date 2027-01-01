// A tap could switch the screen off: a failed I2C read of the PMU's status looks
// like every interrupt at once, PWR's short press included. This drives the REAL
// rtcbat.cpp, which no other suite links -- the emulator stubs the whole file.
#include "Arduino.h"
#include "Preferences.h"
uint32_t g_seed = 1;
FakeSerial Serial; FakeESP ESP; FakeWire Wire;
volatile int g_touchX = 0, g_touchY = 0;
volatile bool g_touchDown = false;
bool wasPressed = false;
uint32_t millis() { return 0; }
void FakeESP::restart() { exit(0); }
int FakeSerial::available() { return 0; }
String FakeSerial::readStringUntil(char) { return String(""); }
void sfxPlay(uint8_t) {}
#include "../../../rtcbat.cpp"
#include <cstdio>

static int bad = 0;
static void check(bool ok, const char *what) {
  printf("  %-58s %s\n", what, ok ? "ok" : "FAIL");
  if (!ok) bad++;
}

int main() {
  batBegin();
  pwrSetup();

  for (int reg = 0; reg <= 3; reg++) {
    gPmuBus = FakePmuBus();
    gPmuBus.failReg = reg;
    uint32_t before = pwrBadReads();
    pwrPoll();
    bool s = pwrShortPressed(), l = pwrLongPressed(), b = batLowWarning();
    char what[64];
    snprintf(what, sizeof what, "failed read (%s %d): no press, no warning", reg == 3 ? "all," : "register", reg);
    check(!s && !l && !b, what);
    check(pwrBadReads() == before + 1, "  ...and it was counted");
  }

  // the companion: the button still works, including across a failed read
  gPmuBus = FakePmuBus();
  gPmuBus.latched = XPOWERS_AXP2101_PKEY_SHORT_IRQ;
  gPmuBus.failReg = 3;
  pwrPoll();
  check(!pwrShortPressed(), "a real press during a failed read waits");
  gPmuBus.failReg = -1;
  pwrPoll();
  check(pwrShortPressed(), "  ...and is delivered by the next good one");
  pwrPoll();
  check(!pwrShortPressed(), "  ...once");

  gPmuBus.latched = XPOWERS_AXP2101_PKEY_LONG_IRQ;
  pwrPoll();
  check(pwrLongPressed() && !pwrShortPressed(), "a long press is only a long press");
  gPmuBus.latched = XPOWERS_AXP2101_WARNING_LEVEL1_IRQ;
  pwrPoll();
  check(batLowWarning() && !pwrShortPressed(), "a low battery is only a low battery");

  // the charge current: nobody gets more than the chip's own setting unasked
  check(pmu.chgWrites == 0, "a board nobody set is left alone at boot");
  check(!batSetCharge(1000) && !batSetCharge(0) && !batSetCharge(65536 + 500) && pmu.chgWrites == 0,
        "anything but 200 or 500 is refused");
  check(batSetCharge(500) && pmu.chg == XPOWERS_AXP2101_CHG_CUR_500MA, "500 is applied at once");
  pmu.chg = XPOWERS_AXP2101_CHG_CUR_200MA;   // the chip lost power
  batBegin();
  check(pmu.chg == XPOWERS_AXP2101_CHG_CUR_500MA, "  ...and again at the next boot");
  check(batSetCharge(200) && pmu.chg == XPOWERS_AXP2101_CHG_CUR_200MA, "200 puts it back");
  batBegin();
  check(pmu.chg == XPOWERS_AXP2101_CHG_CUR_200MA, "  ...and it stays back");

  printf(bad ? "power_test: %d FAILED\n" : "power_test: ok\n", bad);
  return bad ? 1 : 0;
}
