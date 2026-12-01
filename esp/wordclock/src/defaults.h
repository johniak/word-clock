// The values a clock starts with: config.h if there is one, else these.
#pragma once
#include <sdkconfig.h> // which chip this build is for

#if __has_include("config.h")
#include "config.h"
#endif

#ifdef GMT_OFFSET_SEC
#error "config.h is from an older version: replace GMT_OFFSET_SEC and DAYLIGHT_OFFSET_SEC with TIMEZONE and TIMEZONE_NAME (see config.h.example)."
#endif
#if defined(TIMEZONE) != defined(TIMEZONE_NAME)
#error "config.h: define both TIMEZONE and TIMEZONE_NAME, or neither (see config.h.example)."
#endif

#ifndef WIFI_SSID
#define WIFI_SSID ""
#endif
#ifndef WIFI_PASSWORD
#define WIFI_PASSWORD ""
#endif
#ifndef TIMEZONE
#define TIMEZONE_NAME "Europe/Warsaw"
#define TIMEZONE "CET-1CEST,M3.5.0,M10.5.0/3"
#endif
#ifndef USE_SERIAL
#define USE_SERIAL 1
#endif

// One firmware per chip, not per board: the chip decides the default pin and the name shown on the page.
#if CONFIG_IDF_TARGET_ESP32C3
#define WC_BOARD "ESP32-C3"
#define WC_DEFAULT_LED_PIN 4 // 13 is wired to the flash chip on the C3
#define BOOT_PIN 9
#elif CONFIG_IDF_TARGET_ESP32S3
#define WC_BOARD "ESP32-S3"
#define WC_DEFAULT_LED_PIN 13
#define BOOT_PIN 0
#else
#define WC_BOARD "ESP32"
#define WC_DEFAULT_LED_PIN 13
#define BOOT_PIN 0 // the BOOT button on the board; held 3 s, the clock opens its setup network
#endif
#ifndef LED_PIN
#define LED_PIN WC_DEFAULT_LED_PIN
#endif
