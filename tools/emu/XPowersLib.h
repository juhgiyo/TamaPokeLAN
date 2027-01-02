#pragma once
// Just enough of XPowersLib 0.3.4 for power_test to compile the real rtcbat.cpp.
// The interrupt half copies the library's shape on purpose: status registers that
// LATCH until cleared, and a failed read that is stored as (uint8_t)-1.
#include "Arduino.h"
#define AXP2101_SLAVE_ADDRESS 0x34
#define XPOWERS_POWEROFF_4S 0
#define XPOWERS_AXP2101_ALL_IRQ 0xFFFFFFFFu
#define XPOWERS_AXP2101_WARNING_LEVEL2_IRQ (1u << 6)
#define XPOWERS_AXP2101_WARNING_LEVEL1_IRQ (1u << 7)
#define XPOWERS_AXP2101_PKEY_LONG_IRQ (1u << 10)
#define XPOWERS_AXP2101_PKEY_SHORT_IRQ (1u << 11)

enum { XPOWERS_AXP2101_CHG_CUR_200MA = 8, XPOWERS_AXP2101_CHG_CUR_500MA = 11 };

struct FakePmuBus {
  uint32_t latched = 0;   // what the chip is holding
  int failReg = -1;       // this status register's reads fail (3 = all of them)
};
inline FakePmuBus gPmuBus;

struct XPowersPMU {
  uint8_t st[3] = {};
  template <class W> bool begin(W &, int, int, int) { return true; }
  uint64_t getIrqStatus() {
    for (int i = 0; i < 3; i++) {
      bool fail = gPmuBus.failReg == i || gPmuBus.failReg == 3;
      st[i] = fail ? -1 : (gPmuBus.latched >> (8 * i)) & 0xFF;
    }
    return (uint32_t)(st[2] << 16) | (uint32_t)(st[1] << 8) | st[0];
  }
  void clearIrqStatus() { gPmuBus.latched = 0; }
  bool bit(uint32_t m) { return ((uint32_t)st[0] | st[1] << 8 | st[2] << 16) & m; }
  bool isPekeyShortPressIrq() { return bit(XPOWERS_AXP2101_PKEY_SHORT_IRQ); }
  bool isPekeyLongPressIrq() { return bit(XPOWERS_AXP2101_PKEY_LONG_IRQ); }
  bool isDropWarningLevel1Irq() { return bit(XPOWERS_AXP2101_WARNING_LEVEL1_IRQ); }
  bool isDropWarningLevel2Irq() { return bit(XPOWERS_AXP2101_WARNING_LEVEL2_IRQ); }
  uint8_t chg = XPOWERS_AXP2101_CHG_CUR_200MA;
  int chgWrites = 0;
  bool setChargerConstantCurr(uint8_t o) { chg = o; chgWrites++; return true; }
  uint8_t getChargerConstantCurr() { return chg; }
  void setBLDO1Voltage(int) {}
  void enableBLDO1() {}
  bool isBatteryConnect() { return true; }
  int getBatteryPercent() { return 50; }
  bool isCharging() { return false; }
  bool isVbusIn() { return false; }
  void setPowerKeyPressOffTime(int) {}
  void disableIRQ(uint32_t) {}
  void enableIRQ(uint32_t) {}
  void setLowBatWarnThreshold(int) {}
};
