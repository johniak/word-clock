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

  // The clock's own open network, for setting it up. It runs next to the link to a router, and every name
  // asked on it is answered with the clock's address, so a phone opens the clock's page by itself. While it
  // is open the radio does not reconnect by itself: an attempt moves the radio to the router's channel,
  // away from a phone that may be in the middle of the setup.
  virtual void openAccessPoint(const std::string &ssid) = 0;
  virtual void closeAccessPoint() = 0;  // the link to a router only, reconnecting by itself again
  virtual int accessPointClients() = 0;  // devices connected to the clock's own network
  virtual void stopJoining() = 0;        // drops the link or the attempt, and forgets it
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
  static constexpr uint32_t SETUP_AFTER_MS = 180000;  // off the network this long: open the setup network
  static constexpr uint32_t SETUP_RETRY_MS = 300000;  // while it is open, try the old network this often
  static constexpr uint32_t SETUP_TRY_MS = 30000;     // how long such a try may take
  static constexpr uint32_t SETUP_IDLE_MS = 60000;    // on a network and nobody on the setup one: close it
  static constexpr uint32_t SETUP_FORCED_RETRY_MS = 1800000;  // even with a device on it: a laptop may never leave
  static constexpr uint32_t SETUP_JOIN_AGAIN_MS = 10000;  // in setup a change tries again this often (no auto-reconnect)
  static constexpr uint32_t FINISH_DELAY_MS = 3000;   // lets the answer and the page's last screen get out

  Wifi(Radio &radio, Store &store, Settings &settings);

  // A second network to try when the saved one cannot be joined: the one built into the firmware
  // (config.h). Without it, a clock whose network was once set on the page could never be moved to a new
  // router. It is used, not saved: the saved network stays the first choice. Call before begin().
  void fallback(const std::string &ssid, const std::string &password);
  // The name of the clock's own setup network. Without one it never opens. Call before begin().
  void accessPoint(const std::string &ssid);
  void begin(uint32_t nowMs);  // joins the saved network, if there is one; with no network at all opens setup
  void step(uint32_t nowMs);   // loop task

  // Tries another network. It is saved only once the clock has joined it; if it can't, the clock goes
  // back to the one it had and reports "failed". Returns false while an earlier change is still running.
  bool change(const std::string &ssid, const std::string &password, uint32_t nowMs);
  bool setupMode() const { return apOpen_; }  // the setup network is open
  // Closes the setup network after FINISH_DELAY_MS, if the clock is on a network by then.
  void finishSetup(uint32_t nowMs);
  // The BOOT button: forgets the network saved from the page (not the one from config.h), drops the link
  // and opens the setup network.
  void forget(uint32_t nowMs);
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
  bool nextNetwork(std::string &ssid, std::string &password);  // saved and config.h in turns; false: none
  void stayOnline(uint32_t nowMs);
  void openSetup(uint32_t nowMs);
  void closeSetup(uint32_t nowMs);
  void setupStep(uint32_t nowMs);
  void forgetNow(uint32_t nowMs);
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

  // The setup network
  std::string apSsid_;
  bool apOpen_ = false;
  uint32_t lastOnlineMs_ = 0;    // when the clock last had an address, or was busy changing networks
  uint32_t lastClientMs_ = 0;    // when a device was last seen on the setup network (or it opened)
  uint32_t quietSinceMs_ = 0;    // since when nobody has been on it and nothing tried (retries count from here)
  bool retrying_ = false;
  uint32_t retryStartMs_ = 0;
  uint32_t lastRetryMs_ = 0;     // the last retry, or when it opened
  int retryClients_ = 0;         // devices on it when the retry began; only a new one stops the retry
  uint32_t attemptMs_ = 0;       // the last join of the change in progress
  bool finishWanted_ = false, forgetWanted_ = false;
  uint32_t finishAtMs_ = 0;

  bool scanWanted_ = false, scanRunning_ = false, scannedOnce_ = false;
  uint32_t scanStartMs_ = 0, scanDoneMs_ = 0;
  std::vector<Network> networks_;
};

}  // namespace wc
