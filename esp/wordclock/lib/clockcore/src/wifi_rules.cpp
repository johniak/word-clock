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

void Wifi::accessPoint(const std::string &ssid) { apSsid_ = ssid; }

void Wifi::begin(uint32_t nowMs) {
  lastOnlineOrTryMs_ = lastOnlineMs_ = nowMs;
  if (settings_.ssid.empty()) {
    if (!hasFallback()) openSetup(nowMs);  // nothing to join: straight to the setup network
    return;
  }
  join(settings_.ssid, settings_.password);
  fallbackNext_ = hasFallback();
}

bool Wifi::nextNetwork(std::string &ssid, std::string &password) {
  if (!settings_.ssid.empty() && !(fallbackNext_ && hasFallback())) {
    ssid = settings_.ssid;
    password = settings_.password;
    fallbackNext_ = hasFallback();
    return true;
  }
  if (!hasFallback()) return false;
  ssid = fallbackSsid_;
  password = fallbackPassword_;
  fallbackNext_ = false;
  return true;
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
  if (scanRunning_ || uint32_t(nowMs - lastOnlineOrTryMs_) < REJOIN_MS) return;
  std::string ssid, password;
  if (!nextNetwork(ssid, password)) return;
  lastOnlineOrTryMs_ = nowMs;
  join(ssid, password);
}

void Wifi::openSetup(uint32_t nowMs) {
  if (apSsid_.empty()) return;
  // A radio still hunting for a router would keep moving the setup network off its channel
  if (!radio_.connected()) radio_.stopJoining();
  radio_.openAccessPoint(apSsid_);
  apOpen_ = true;
  lastClientMs_ = quietSinceMs_ = lastRetryMs_ = nowMs;
  retrying_ = finishWanted_ = false;
}

void Wifi::closeSetup(uint32_t nowMs) {
  radio_.closeAccessPoint();
  apOpen_ = retrying_ = finishWanted_ = false;
  lastOnlineOrTryMs_ = lastOnlineMs_ = nowMs;
}

void Wifi::finishSetup(uint32_t nowMs) {
  if (!apOpen_) return;
  finishWanted_ = true;
  finishAtMs_ = nowMs + FINISH_DELAY_MS;
}

void Wifi::forget(uint32_t) { forgetWanted_ = true; }

void Wifi::forgetNow(uint32_t nowMs) {
  saveWifi(store_, "", "");  // read back as "nothing saved": the network from config.h takes its place
  settings_.ssid.clear();
  settings_.password.clear();
  workingSsid_.clear();
  workingPassword_.clear();
  fallbackNext_ = false;
  if (stage_ != Stage::None) {
    stage_ = Stage::None;
    state_.phase = WifiPhase::Failed;
  }
  radio_.stopJoining();
  if (!apOpen_) openSetup(nowMs);
}

// The setup network is open. Close it once it has done its job; while nobody uses it, look for the old
// network now and then.
void Wifi::setupStep(uint32_t nowMs) {
  bool connected = radio_.connected();
  int clients = radio_.accessPointClients();
  if (clients > 0) lastClientMs_ = quietSinceMs_ = nowMs;

  if (retrying_) {
    if (joined()) {
      retrying_ = false;
    } else if (clients > retryClients_ || uint32_t(nowMs - retryStartMs_) >= SETUP_TRY_MS) {
      radio_.stopJoining();  // a phone arrived, or the old network is still not there
      retrying_ = false;
      quietSinceMs_ = nowMs;
    }
  }
  if (stage_ != Stage::None) return;

  if (finishWanted_ && int32_t(nowMs - finishAtMs_) >= 0) {
    finishWanted_ = false;
    if (connected) closeSetup(nowMs);
    return;
  }
  if (connected && !retrying_ && uint32_t(nowMs - lastClientMs_) >= SETUP_IDLE_MS) {
    closeSetup(nowMs);
    return;
  }
  // With nobody on it, every few minutes. A device that stays on it (a laptop that remembers the open
  // network) must not keep the clock off its router for good, so now and then also with one.
  bool quietTurn = clients == 0 && uint32_t(nowMs - quietSinceMs_) >= SETUP_RETRY_MS;
  bool forcedTurn = uint32_t(nowMs - lastRetryMs_) >= SETUP_FORCED_RETRY_MS;
  if (!connected && !retrying_ && !scanWanted_ && !scanRunning_ && (quietTurn || forcedTurn)) {
    quietSinceMs_ = lastRetryMs_ = nowMs;
    retryClients_ = clients;
    std::string ssid, password;
    if (nextNetwork(ssid, password)) {
      join(ssid, password);
      retrying_ = true;
      retryStartMs_ = nowMs;
    }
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
  if (forgetWanted_) {
    forgetWanted_ = false;
    forgetNow(nowMs);
  }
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
      if (!apOpen_) stayOnline(nowMs);
      break;
    case Stage::Waiting:
      // The radio cannot join while it scans; a scan ends within SCAN_TIMEOUT_MS
      if (elapsed >= CHANGE_START_MS && !scanRunning_) {
        join(newSsid_, newPassword_);
        stage_ = Stage::Trying;
        stageStartMs_ = attemptMs_ = nowMs;
      }
      break;
    case Stage::Trying:
      if (joined()) {
        saveWifi(store_, newSsid_, newPassword_);  // if flash refuses, the clock is still on the new network
        settings_.ssid = newSsid_;
        settings_.password = newPassword_;
        state_ = {WifiPhase::Connected, newSsid_, radio_.ip()};
        stage_ = Stage::None;
      } else if (elapsed >= CONNECT_WAIT_MS && apOpen_) {
        // In setup there is no way back: the old network is the one that was not working
        radio_.stopJoining();
        state_.phase = WifiPhase::Failed;
        stage_ = Stage::None;
        quietSinceMs_ = nowMs;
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
      } else if (apOpen_ && !radio_.connected() && uint32_t(nowMs - attemptMs_) >= SETUP_JOIN_AGAIN_MS) {
        // The radio does not reconnect by itself while the setup network is open, and one missed
        // handshake must not read as a wrong password
        join(newSsid_, newPassword_);
        attemptMs_ = nowMs;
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

  if (apOpen_) setupStep(nowMs);
  if (radio_.connected() || stage_ != Stage::None) lastOnlineMs_ = nowMs;  // a change is not "off the network"
  else if (!apOpen_ && uint32_t(nowMs - lastOnlineMs_) >= SETUP_AFTER_MS) openSetup(nowMs);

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
