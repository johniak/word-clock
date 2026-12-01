// Settings in the chip's flash (NVS). They survive a firmware update.
#pragma once
#include <Preferences.h>

#include "settings.h"

class NvsStore : public wc::Store {
 public:
  void begin() { prefs_.begin("wordclock", false); }

  bool get(const char *key, std::string &value) override {
    if (!prefs_.isKey(key)) return false;
    value = prefs_.getString(key, "").c_str();
    return true;
  }
  bool put(const char *key, const std::string &value) override {
    return prefs_.putString(key, value.c_str()) == value.size();
  }

 private:
  Preferences prefs_;
};
