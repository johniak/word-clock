// Word clock firmware for ESP32, ESP32-S3 and ESP32-C3.
// What the clock does lives in lib/clockcore (and is tested on a computer); this file wires it to the chip.
#include <Arduino.h>
#include <ESPmDNS.h>
#include <esp_random.h>

#include "EspDisplay.h"
#include "EspPlatform.h"
#include "EspRadio.h"
#include "GifPlayer.h"
#include "HttpServer.h"
#include "NvsStore.h"
#include "SerialHelper.h"
#include "api.h"
#include "app.h"
#include "defaults.h"
#include "hold_button.h"
#include "version.h"
#include "web_assets.h"

static const char *const GIF_URL =
    "https://raw.githubusercontent.com/johniak/word-clock/refs/heads/main/raspberry-pi/heart_art_small.gif";
static const uint32_t GIF_RETRY_MS = 60000;

static EspDisplay display(LED_PIN);
static EspRadio radio;
static NvsStore store;
static EspPlatform platform;
static GifPlayer gifPlayer;
static wc::HoldButton bootButton;

static wc::App app(display, radio, store, platform, &gifPlayer,
                   wc::Settings{WIFI_SSID, WIFI_PASSWORD, TIMEZONE_NAME, TIMEZONE, 100},
                   [] { return wc::COLORS[esp_random() % wc::COLOR_COUNT]; });
static wc::Api *api;
static HttpServer *http;

static char hostname[20];  // wordclock-3fa2
static char apSsid[20];    // WordClock-3FA2

void setup()
{
  initSerial();
  display.begin();
  store.begin();

  // The last two bytes of the chip's address tell clocks on one network apart
  uint64_t mac = ESP.getEfuseMac();
  unsigned tail = (unsigned)(((mac >> 32) & 0xFF) << 8 | ((mac >> 40) & 0xFF));
  snprintf(hostname, sizeof hostname, "wordclock-%04x", tail);
  snprintf(apSsid, sizeof apSsid, "WordClock-%04X", tail);

  pinMode(BOOT_PIN, INPUT_PULLUP);
  radio.begin(hostname);
  // Starts the time sync. It also sets the zone to UTC, so it has to come before app.begin(),
  // which puts the stored zone back.
  configTzTime("UTC0", "pool.ntp.org");
  app.setupNetworkName(apSsid);
  app.begin(millis());

  api = new wc::Api(app, wc::Info{WC_BOARD, hostname, apSsid, WC_VERSION}, WEB_ASSETS, WEB_ASSET_COUNT);
  http = new HttpServer(*api);
  http->begin();
  if (MDNS.begin(hostname))
    MDNS.addService("http", "tcp", 80);

  SERIAL_PRINT("Word clock ");
  SERIAL_PRINT(WC_VERSION);
  SERIAL_PRINT(" on ");
  SERIAL_PRINT(WC_BOARD);
  SERIAL_PRINT(". Its page: http://");
  SERIAL_PRINT(hostname);
  SERIAL_PRINTLN(".local/");
}

void loop()
{
  uint32_t now = millis();
  if (bootButton.update(digitalRead(BOOT_PIN) == LOW, now))
  {
    SERIAL_PRINTLN("BOOT held: forgetting the Wi-Fi");
    app.forgetWifi(now);
  }
  app.loopStep(now);
  radio.service();

  static bool setupShown = false;
  if (app.setupMode() != setupShown)
  {
    setupShown = !setupShown;
    SERIAL_PRINT(setupShown ? "Setup network open: " : "Setup network closed");
    SERIAL_PRINTLN(setupShown ? (String(apSsid) + ", http://192.168.4.1/").c_str() : "");
  }

  static uint32_t seenAddresses = 0;
  if (radio.addressCount() != seenAddresses && radio.connected())
  {
    seenAddresses = radio.addressCount();
    SERIAL_PRINT("Wi-Fi: ");
    SERIAL_PRINT(radio.ssid().c_str());
    SERIAL_PRINT(", http://");
    SERIAL_PRINT(radio.ip().c_str());
    SERIAL_PRINTLN("/");
  }

  // The hourly animation is fetched once the clock is online. The download holds this loop for a
  // few seconds (the page keeps answering), so it is not tried during a Wi-Fi change.
  static uint32_t lastGifTry = 0;
  static bool gifTried = false;
  if (!gifPlayer.available() && radio.connected() && app.wifiState().phase != wc::WifiPhase::Connecting &&
      (!gifTried || uint32_t(now - lastGifTry) >= GIF_RETRY_MS))
  {
    gifTried = true;
    gifPlayer.download(GIF_URL);
    lastGifTry = millis();
  }

  delay(5);
}
