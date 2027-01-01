#include "rtcbat.h"
#include "pin_config.h"  // define XPOWERS_CHIP_AXP2101
#include <Wire.h>
#include <time.h>
#include <SensorPCF85063.hpp>
#include <XPowersLib.h>
#include <Preferences.h>

static SensorPCF85063 rtc;
static XPowersPMU pmu;
static bool rtcOk = false;
static bool pmuOk = false;

bool rtcBegin() {
  rtcOk = rtc.begin(Wire, IIC_SDA, IIC_SCL);
  if (!rtcOk) Serial.println("PCF85063 not detected");
  return rtcOk;
}

uint32_t rtcEpoch() {
  if (!rtcOk) return 0;
  RTC_DateTime t = rtc.getDateTime();
  if (t.getYear() < 2025 || t.getYear() > 2120) return 0;  // sin hora valida
  struct tm tmv = {};
  tmv.tm_year = t.getYear() - 1900;
  tmv.tm_mon = t.getMonth() - 1;
  tmv.tm_mday = t.getDay();
  tmv.tm_hour = t.getHour();
  tmv.tm_min = t.getMinute();
  tmv.tm_sec = t.getSecond();
  time_t e = mktime(&tmv);  // TZ por defecto = UTC, consistente con gmtime_r
  return e > 0 ? (uint32_t)e : 0;
}

void rtcSetEpoch(uint32_t e) {
  if (!rtcOk) return;
  time_t tt = e;
  struct tm tmv;
  gmtime_r(&tt, &tmv);
  rtc.setDateTime(RTC_DateTime(tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday,
                               tmv.tm_hour, tmv.tm_min, tmv.tm_sec));
}

// The charge current belongs to the BATTERY in this board, so it has its own NVS
// namespace: a WIPE must not reset it, and EXPORT must not carry it to a board
// with a smaller cell. That is also why it is not in SAVE_FIELDS.
static const char *const HW_NS = "hw";
static const char *const HW_CHARGE = "chgma";

static bool applyCharge(uint16_t ma) {
  uint8_t opt = ma == 500 ? XPOWERS_AXP2101_CHG_CUR_500MA : XPOWERS_AXP2101_CHG_CUR_200MA;
  return pmu.setChargerConstantCurr(opt) && pmu.getChargerConstantCurr() == opt;
}

// Two choices, not any number: 200 mA takes about nine hours to fill 2000 mAh,
// but nothing here senses the battery's temperature or knows its size, so there
// is no room for a typing mistake.
bool batSetCharge(long ma) {
  if (!pmuOk || (ma != 200 && ma != 500)) return false;
  Preferences hw;
  if (!hw.begin(HW_NS, false)) return false;
  bool saved = hw.putUShort(HW_CHARGE, ma) != 0;
  hw.end();
  return saved && applyCharge(ma);
}

bool batBegin() {
  pmuOk = pmu.begin(Wire, AXP2101_SLAVE_ADDRESS, IIC_SDA, IIC_SCL);
  if (!pmuOk) Serial.println("AXP2101 not detected");
  // Only a board somebody has set with BAT 500 is touched; the rest keep the
  // chip's own 200 mA.
  Preferences hw;
  if (pmuOk && hw.begin(HW_NS, true)) {
    if (hw.getUShort(HW_CHARGE, 0) == 500 && !applyCharge(500)) Serial.println("charge current not set");
    hw.end();
  }
  return pmuOk;
}

// Enciende la alimentacion de la AMOLED. En la Waveshare 1.75 el panel (OLED VDD)
// cuelga del rail BLDO1 a 3.3V del AXP2101. El firmware daba por hecho que estaba
// encendido; si el PMU se resetea (drenaje total), BLDO1 queda OFF y la pantalla
// se ve negra aunque el resto funcione. Hay que llamarla ANTES de gfx->begin().
void pmuEnablePanel() {
  if (!pmu.begin(Wire, AXP2101_SLAVE_ADDRESS, IIC_SDA, IIC_SCL)) {
    Serial.println("AXP2101 not detected (pmuEnablePanel)");
    return;
  }
  pmu.setBLDO1Voltage(3300);   // OLED VDD
  pmu.enableBLDO1();
}

// el estado de energia (I2C) se cachea ~2 s: leerlo en cada frame del loop
// metia trafico I2C inutil y podia oscilar (parpadeo de brillo)
static uint32_t powerCacheT = 0;
static int cachedPct = -1;
static bool cachedCharging = false, cachedUsb = true;

static void refreshPower() {
  uint32_t now = millis();
  if (powerCacheT && now - powerCacheT < 2000) return;
  powerCacheT = now ? now : 1;
  if (!pmuOk) { cachedPct = -1; cachedCharging = false; cachedUsb = true; return; }
  cachedPct = pmu.isBatteryConnect() ? pmu.getBatteryPercent() : -1;
  cachedCharging = pmu.isCharging();
  cachedUsb = pmu.isVbusIn();
}

int batPercent() { refreshPower(); return cachedPct; }
bool batCharging() { refreshPower(); return cachedCharging; }
bool usbPresent() { refreshPower(); return cachedUsb; }

void pwrSetup() {
  if (!pmuOk) return;
  // A 4-second hold is a HARDWARE power-off inside the AXP2101: the rails drop
  // and the firmware is never told. That is why the long-press interrupt below
  // matters -- it fires at the PMU's long-press threshold, which comes BEFORE
  // the off threshold, and is the only warning the board can get that it is
  // about to lose power. The lead time is the PMU's, not ours, so measure it on
  // hardware before relying on it for anything slower than one NVS write; if it
  // turns out too tight, XPOWERS_POWEROFF_6S widens the gap at the cost of a
  // longer hold to switch the thing off.
  //
  // Deliberately NOT disableLongPressShutdown() plus a software pmu.shutdown():
  // that is the tidier design, but it makes powering the device off depend on
  // the firmware still running, and a hang would leave the player with no way
  // out short of draining the battery.
  pmu.setPowerKeyPressOffTime(XPOWERS_POWEROFF_4S);
  pmu.disableIRQ(XPOWERS_AXP2101_ALL_IRQ);
  pmu.enableIRQ(XPOWERS_AXP2101_PKEY_SHORT_IRQ | XPOWERS_AXP2101_PKEY_LONG_IRQ |
                XPOWERS_AXP2101_WARNING_LEVEL1_IRQ |
                XPOWERS_AXP2101_WARNING_LEVEL2_IRQ);
  // The gauge's own warning, so a save can be flushed before the battery browns
  // out rather than after. batPercent() was only ever used to draw an icon.
  pmu.setLowBatWarnThreshold(15);
  pmu.clearIrqStatus();
}

// The AXP2101 LATCHES its interrupts and one register read reports all of them,
// so there can be only ONE poller: two callers each doing getIrqStatus() and
// then clearIrqStatus() would clear the bit the other had not looked at yet.
// This reads once, remembers what it saw, and clears; the accessors below
// consume what was remembered.
//
// It also clears UNCONDITIONALLY. The old code cleared only when it had seen a
// short press, which was harmless while short press was the only interrupt
// enabled and is not any more -- an unacknowledged long-press or low-battery bit
// would stay latched forever and every later read would see it again.
static bool sawShort = false, sawLong = false, sawLowBat = false;
static uint32_t badReads = 0;

// A failed I2C read comes back from the library as -1, which it stores in a
// uint8_t: 0xFF, every interrupt at once, PWR's short press included. That
// switched the screen off with nobody near the button. No real status register
// has all eight bits set (one holds opposites, such as USB in and USB out).
static bool readFailed(uint32_t st) {
  return (st & 0xFF) == 0xFF || ((st >> 8) & 0xFF) == 0xFF || ((st >> 16) & 0xFF) == 0xFF;
}

void pwrPoll() {
  if (!pmuOk) return;
  if (readFailed((uint32_t)pmu.getIrqStatus())) {
    badReads++;
    return;   // NOT cleared: a real press stays latched for the next poll
  }
  if (pmu.isPekeyShortPressIrq()) sawShort = true;
  if (pmu.isPekeyLongPressIrq()) sawLong = true;
  if (pmu.isDropWarningLevel1Irq() || pmu.isDropWarningLevel2Irq()) sawLowBat = true;
  pmu.clearIrqStatus();
}

bool pwrShortPressed() { bool hit = sawShort; sawShort = false; return hit; }
bool pwrLongPressed() { bool hit = sawLong; sawLong = false; return hit; }
uint32_t pwrBadReads() { return badReads; }

// Registers are read raw rather than through the library, whose getters cannot
// tell a failed read from a real setting of 0. This only reads.
static int pmuReg(uint8_t reg) {
  Wire.beginTransmission(AXP2101_SLAVE_ADDRESS);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return -1;
  if (Wire.requestFrom(AXP2101_SLAVE_ADDRESS, 1) != 1) return -1;
  return Wire.read();
}

void batPrintCharger() {
  if (!pmuOk) { Serial.println("bat: no PMU"); return; }
  static const uint8_t REGS[] = {0x00, 0x01, 0x15, 0x16, 0x18, 0x30, 0x34, 0x35, 0x38,
                                 0x39, 0x50, 0x61, 0x62, 0x63, 0x64, 0x65, 0xA4};
  int v[sizeof(REGS)];
  bool ok = true;
  Serial.print("pmu");
  for (size_t i = 0; i < sizeof(REGS); i++) {
    v[i] = pmuReg(REGS[i]);
    if (v[i] < 0) { ok = false; Serial.printf(" %02X=--", REGS[i]); }
    else Serial.printf(" %02X=%02X", REGS[i], v[i]);
  }
  Serial.println();
  if (!ok) { Serial.println("bat: read failed, try again"); return; }
  static const char *const PHASE[8] = {"trickle", "precharge", "constant-current",
                                       "constant-voltage", "done", "not-charging", "?", "?"};
  static const int USB_MA[8] = {100, 500, 900, 1000, 1500, 2000, -1, -1};
  int n = v[12] & 0x1F;   // 25 mA steps up to 200, then 100 mA steps
  Serial.printf("bat pct=%d charging=%d phase=%s set=%dmA usblimit=%dmA\n", v[16],
                (v[1] >> 5) == 1, PHASE[v[1] & 7], n <= 8 ? n * 25 : 200 + (n - 8) * 100,
                USB_MA[v[3] & 7]);
  Serial.printf("bat inputlimited=%d hotlimited=%d vbat=%dmV vbus=%dmV\n", v[0] & 1,
                (v[0] >> 1) & 1, (v[6] & 0x1F) << 8 | v[7], (v[8] & 0x3F) << 8 | v[9]);
}

bool batLowWarning() { bool hit = sawLowBat; sawLowBat = false; return hit; }
