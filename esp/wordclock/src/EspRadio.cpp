#include "EspRadio.h"

#include <WiFi.h>

void EspRadio::begin(const char *hostname) {
  WiFi.persistent(false);  // the clock keeps the network in its own settings, and only once it has joined it
  WiFi.setHostname(hostname);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);  // quick, but it gives up in some cases; Wifi::stayOnline covers those
  // WiFi.status() goes on reading "connected" for a moment after a new join; a new address is the proof
  // that the join worked (see Wifi::joined).
  WiFi.onEvent([this](arduino_event_id_t, arduino_event_info_t) { addresses_++; }, ARDUINO_EVENT_WIFI_STA_GOT_IP);
}

void EspRadio::join(const std::string &ssid, const std::string &password) {
  // Forgetting the current network first makes begin() connect every time. Asked for the network it
  // is already on, it would otherwise do nothing, and the link would be left dropped.
  WiFi.disconnect(false, true);
  WiFi.begin(ssid.c_str(), password.empty() ? nullptr : password.c_str());
}

bool EspRadio::connected() { return WiFi.status() == WL_CONNECTED; }

std::string EspRadio::ssid() { return connected() ? WiFi.SSID().c_str() : ""; }

std::string EspRadio::ip() { return connected() ? WiFi.localIP().toString().c_str() : ""; }

int EspRadio::rssi() { return WiFi.RSSI(); }

void EspRadio::startScan() {
  WiFi.scanDelete();
  WiFi.scanNetworks(true);  // in the background
}

int EspRadio::scanDone(std::vector<wc::Network> &out) {
  int found = WiFi.scanComplete();
  if (found == WIFI_SCAN_RUNNING) return 0;
  if (found < 0) return -1;
  for (int i = 0; i < found; i++)
    out.push_back({WiFi.SSID(i).c_str(), int(WiFi.RSSI(i)), WiFi.encryptionType(i) != WIFI_AUTH_OPEN});
  WiFi.scanDelete();
  return 1;
}

void EspRadio::openAccessPoint(const std::string &ssid) {
  // Reconnecting by itself would take the radio off the setup network's channel at any moment
  WiFi.setAutoReconnect(false);
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(ssid.c_str());  // no password: an open network
  // Every name is the clock: a phone's "is there internet?" check lands on the page, so it opens by itself
  dns_.setErrorReplyCode(DNSReplyCode::NoError);
  dns_.start(53, "*", WiFi.softAPIP());
  apOpen_ = true;
}

void EspRadio::closeAccessPoint() {
  dns_.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  apOpen_ = false;
}

int EspRadio::accessPointClients() { return apOpen_ ? WiFi.softAPgetStationNum() : 0; }

void EspRadio::stopJoining() { WiFi.disconnect(false, true); }

void EspRadio::service() {
  if (apOpen_) dns_.processNextRequest();
}
