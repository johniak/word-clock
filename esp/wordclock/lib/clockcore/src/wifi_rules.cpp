#include "wifi_rules.h"

#include <algorithm>

namespace wc {

Wifi::Wifi(Radio &radio, Store &store, Settings &settings) : radio_(radio), store_(store), settings_(settings) {}

void Wifi::fallback(const std::string &ssid, const std::string &password) {
  fallbackSsid_ = ssid;
  fallbackPassword_ = password;
}

bool Wifi::hasFallback() const {
  return !fallbackSsid_.empty() && (fallbackSsid_ != settings_.ssid || fallbackPassword_ != settings_.password);
}

void Wifi::begin(uint32_t nowMs) {
  lastOnlineOrTryMs_ = nowMs;
  if (settings_.ssid.empty()) return;
  join(settings_.ssid, settings_.password);
  fallbackNext_ = hasFallback();
}

// Nobody is changing the network: if the clock is off it, join again every REJOIN_MS, the saved network
// and the one from config.h in turns. The radio's own reconnect gives up in some cases (a router that
// says goodbye before it restarts, for one), and the page is the only way to reach the clock.
void Wifi::stayOnline(uint32_t nowMs) {
  if (radio_.connected()) {
    lastOnlineOrTryMs_ = nowMs;
    fallbackNext_ = false;  // after a lost link the saved network comes first
    return;
  }
  if (settings_.ssid.empty() || scanRunning_ || uint32_t(nowMs - lastOnlineOrTryMs_) < REJOIN_MS) return;
  lastOnlineOrTryMs_ = nowMs;
  if (fallbackNext_ && hasFallback()) {
    join(fallbackSsid_, fallbackPassword_);
    fallbackNext_ = false;
  } else {
    join(settings_.ssid, settings_.password);
    fallbackNext_ = hasFallback();
  }
}

void Wifi::join(const std::string &ssid, const std::string &password) {
  addressesAtJoin_ = radio_.addressCount();
  triedSsid_ = ssid;
  triedPassword_ = password;
  workingNoted_ = false;
  radio_.join(ssid, password);
}

// The radio goes on reporting the old link for a moment after a new join. Counting addresses tells a
// fresh connection from that leftover, which matters most when the "new" network has the same name.
bool Wifi::joined() { return radio_.connected() && radio_.addressCount() != addressesAtJoin_; }

bool Wifi::change(const std::string &ssid, const std::string &password, uint32_t nowMs) {
  if (state_.phase == WifiPhase::Connecting) return false;
  state_ = {WifiPhase::Connecting, ssid, ""};
  newSsid_ = ssid;
  newPassword_ = password;
  stage_ = Stage::Waiting;
  stageStartMs_ = nowMs;
  scanWanted_ = false;  // a scan asked for but not started would disturb the join; the old list stays
  return true;
}

void Wifi::step(uint32_t nowMs) {
  if (scanWanted_ && stage_ == Stage::None) {
    scanWanted_ = false;
    scanRunning_ = true;
    scanStartMs_ = nowMs;
    radio_.startScan();
  } else if (scanRunning_) {
    std::vector<Network> found;
    int done = radio_.scanDone(found);
    if (done == 0 && uint32_t(nowMs - scanStartMs_) >= SCAN_TIMEOUT_MS) done = -1;
    if (done != 0) finishScan(done > 0 ? std::move(found) : std::vector<Network>(), nowMs);
  }

  // The way back after a failed change leads to the network that last worked. That is not always the
  // saved one: the clock may be running on the network from config.h.
  if (!workingNoted_ && joined()) {
    workingSsid_ = triedSsid_;
    workingPassword_ = triedPassword_;
    workingNoted_ = true;
  }

  uint32_t elapsed = nowMs - stageStartMs_;
  switch (stage_) {
    case Stage::None:
      stayOnline(nowMs);
      break;
    case Stage::Waiting:
      // The radio cannot join while it scans; a scan ends within SCAN_TIMEOUT_MS
      if (elapsed >= CHANGE_START_MS && !scanRunning_) {
        join(newSsid_, newPassword_);
        stage_ = Stage::Trying;
        stageStartMs_ = nowMs;
      }
      break;
    case Stage::Trying:
      if (joined()) {
        saveWifi(store_, newSsid_, newPassword_);  // if flash refuses, the clock is still on the new network
        settings_.ssid = newSsid_;
        settings_.password = newPassword_;
        state_ = {WifiPhase::Connected, newSsid_, radio_.ip()};
        stage_ = Stage::None;
      } else if (elapsed >= CONNECT_WAIT_MS) {
        bool worked = !workingSsid_.empty();
        if (!worked && settings_.ssid.empty()) {
          state_.phase = WifiPhase::Failed;
          stage_ = Stage::None;
        } else {
          // copies: join() writes triedSsid_, which these may be
          std::string ssid = worked ? workingSsid_ : settings_.ssid;
          std::string password = worked ? workingPassword_ : settings_.password;
          join(ssid, password);
          stage_ = Stage::GoingBack;
          stageStartMs_ = nowMs;
        }
      }
      break;
    case Stage::GoingBack:
      if (joined() || elapsed >= FALLBACK_WAIT_MS) {
        state_.phase = WifiPhase::Failed;
        stage_ = Stage::None;
      }
      break;
  }

  if (stage_ != Stage::None) lastOnlineOrTryMs_ = nowMs;  // a change does its own joins; rejoins wait their turn after it

  status_.connected = radio_.connected();
  status_.ssid = status_.connected ? radio_.ssid() : "";
  status_.ip = status_.connected ? radio_.ip() : "";
  status_.rssi = status_.connected ? radio_.rssi() : 0;
}

bool Wifi::scan(bool refresh, uint32_t nowMs, std::vector<Network> &out) {
  if (scanWanted_ || scanRunning_) return false;
  bool stale = !scannedOnce_ || uint32_t(nowMs - scanDoneMs_) > SCAN_FRESH_MS;
  if ((stale || refresh) && stage_ == Stage::None) {
    scanWanted_ = true;  // started from step(), on the loop task
    return false;
  }
  out = networks_;
  return true;
}

void Wifi::finishScan(std::vector<Network> found, uint32_t nowMs) {
  std::vector<Network> best;  // the strongest entry per name; hidden networks dropped
  for (const auto &net : found) {
    if (net.ssid.empty()) continue;
    auto same = std::find_if(best.begin(), best.end(), [&](const Network &b) { return b.ssid == net.ssid; });
    if (same == best.end()) best.push_back(net);
    else if (net.rssi > same->rssi) *same = net;
  }
  std::stable_sort(best.begin(), best.end(), [](const Network &a, const Network &b) { return a.rssi > b.rssi; });
  networks_ = std::move(best);
  scanRunning_ = false;
  scannedOnce_ = true;
  scanDoneMs_ = nowMs;
}

}  // namespace wc
