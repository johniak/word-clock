// The chip's clock and time zone.
#pragma once
#include <stdlib.h>
#include <time.h>

#include "app.h"

class EspPlatform : public wc::Platform {
 public:
  // Not getLocalTime(): that one waits up to five seconds for a first sync, and this runs in the loop.
  bool localTime(int &hour24, int &minute) override {
    time_t now = time(nullptr);
    struct tm local;
    localtime_r(&now, &local);
    hour24 = local.tm_hour;
    minute = local.tm_min;
    return local.tm_year >= 2024 - 1900;  // before the first sync the chip thinks it is 1970
  }
  void applyTimezone(const std::string &posix) override {
    setenv("TZ", posix.c_str(), 1);
    tzset();
  }
};
