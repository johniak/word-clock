// The chip's Wi-Fi, as the clock's rules (lib/clockcore/src/wifi_rules.h) want to see it.
#pragma once
#include <DNSServer.h>

#include <atomic>

#include "wifi_rules.h"

class EspRadio : public wc::Radio {
 public:
  void begin(const char *hostname);

  void join(const std::string &ssid, const std::string &password) override;
  bool connected() override;
  uint32_t addressCount() override { return addresses_; }
  std::string ssid() override;
  std::string ip() override;
  int rssi() override;
  void startScan() override;
  int scanDone(std::vector<wc::Network> &out) override;
  void openAccessPoint(const std::string &ssid) override;
  void closeAccessPoint() override;
  int accessPointClients() override;
  void stopJoining() override;

  void service();  // loop task, often: answers the setup network's name lookups

 private:
  std::atomic<uint32_t> addresses_{0};
  DNSServer dns_;
  bool apOpen_ = false;  // counted on the Wi-Fi event task, read on the loop task
};
