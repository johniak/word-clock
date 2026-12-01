// The Wi-Fi rules: joining the saved network, changing it with a way back, and scanning.
// The radio itself is behind an interface, so the rules are tested on a computer.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "settings.h"

namespace wc {

struct Network {
  std::string ssid;
  int rssi;  // dBm
  bool secure;
};

struct Radio {  // only ever called from the loop task
  // Drops the link it has and starts joining, also when asked for the network it is already on.
  // Returns at once.
  virtual void join(const std::string &ssid, const std::string &password) = 0;
  virtual bool connected() = 0;         // the link is up and has an address
  virtual uint32_t addressCount() = 0;  // how many times the radio has been given an address so far
  virtual std::string ssid() = 0;       // "" when not connected
  virtual std::string ip() = 0;         // "" when not connected
  virtual int rssi() = 0;
  virtual void startScan() = 0;
  virtual int scanDone(std::vector<Network> &out) = 0;  // 0 still running, 1 done (out filled), -1 failed
  virtual ~Radio() {}
};

struct WifiStatus {
  bool connected = false;
  std::string ssid, ip;
  int rssi = 0;
};

enum class WifiPhase { Idle, Connecting, Connected, Failed };

struct WifiState {  // the last change of network; the ssid is "" before any
  WifiPhase phase = WifiPhase::Idle;
  std::string ssid, ip;
};

class Wifi {  // not thread-safe: App locks around it
 public:
  static constexpr uint32_t CHANGE_START_MS = 1000;    // lets the answer to the request get out first
  static constexpr uint32_t CONNECT_WAIT_MS = 30000;   // how long the new network is tried
  static constexpr uint32_t FALLBACK_WAIT_MS = 20000;  // how long the way back may take
  static constexpr uint32_t REJOIN_MS = 30000;         // off the network this long: join again
  static constexpr uint32_t SCAN_FRESH_MS = 15000;
  static constexpr uint32_t SCAN_TIMEOUT_MS = 20000;

  Wifi(Radio &radio, Store &store, Settings &settings);

  // A second network to try when the saved one cannot be joined: the one built into the firmware
  // (config.h). Without it, a clock whose network was once set on the page could never be moved to a new
  // router. It is used, not saved: the saved network stays the first choice. Call before begin().
  void fallback(const std::string &ssid, const std::string &password);
  void begin(uint32_t nowMs);  // joins the saved network, if there is one
  void step(uint32_t nowMs);   // loop task

  // Tries another network. It is saved only once the clock has joined it; if it can't, the clock goes
  // back to the one it had and reports "failed". Returns false while an earlier change is still running.
  bool change(const std::string &ssid, const std::string &password, uint32_t nowMs);
  WifiState state() const { return state_; }
  WifiStatus status() const { return status_; }  // as of the last step()

  // The networks in range. Returns false while a scan runs. A result is reused for 15 s after the scan
  // that made it finished; `refresh` asks for a new scan at once.
  bool scan(bool refresh, uint32_t nowMs, std::vector<Network> &out);

 private:
  enum class Stage { None, Waiting, Trying, GoingBack };

  void join(const std::string &ssid, const std::string &password);
  bool joined();  // the radio got an address after the last join()
  bool hasFallback() const;
  void stayOnline(uint32_t nowMs);
  void finishScan(std::vector<Network> found, uint32_t nowMs);

  Radio &radio_;
  Store &store_;
  Settings &settings_;
  WifiStatus status_;
  WifiState state_;

  Stage stage_ = Stage::None;
  uint32_t stageStartMs_ = 0;
  std::string newSsid_, newPassword_;
  uint32_t addressesAtJoin_ = 0;
  std::string triedSsid_, triedPassword_;      // what the last join() asked for
  std::string workingSsid_, workingPassword_;  // the last network that gave the clock an address
  bool workingNoted_ = false;

  std::string fallbackSsid_, fallbackPassword_;
  uint32_t lastOnlineOrTryMs_ = 0;  // when the clock was last on a network, or last tried to get on one
  bool fallbackNext_ = false;

  bool scanWanted_ = false, scanRunning_ = false, scannedOnce_ = false;
  uint32_t scanStartMs_ = 0, scanDoneMs_ = 0;
  std::vector<Network> networks_;
};

}  // namespace wc
