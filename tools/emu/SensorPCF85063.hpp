#pragma once
// Just enough of SensorLib's RTC for power_test to compile the real rtcbat.cpp.
#include "Arduino.h"
struct RTC_DateTime {
  RTC_DateTime(int = 0, int = 0, int = 0, int = 0, int = 0, int = 0) {}
  int getYear() { return 0; }
  int getMonth() { return 1; }
  int getDay() { return 1; }
  int getHour() { return 0; }
  int getMinute() { return 0; }
  int getSecond() { return 0; }
};
struct SensorPCF85063 {
  template <class W> bool begin(W &, int, int) { return true; }
  RTC_DateTime getDateTime() { return RTC_DateTime(); }
  void setDateTime(RTC_DateTime) {}
};
