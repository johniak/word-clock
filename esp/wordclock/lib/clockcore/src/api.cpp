#include "api.h"

#include <ArduinoJson.h>
#include <cctype>
#include <cstdio>

#include "validate.h"

namespace wc {

namespace {

const char *const JSON_TYPE = "application/json";

Response json(int status, const JsonDocument &doc) {
  Response res;
  res.status = status;
  res.contentType = JSON_TYPE;
  serializeJson(doc, res.body);
  return res;
}

Response error(int status, const char *code, const std::string &message) {
  JsonDocument doc;
  doc["error"] = code;
  doc["message"] = message;
  return json(status, doc);
}

Response ok(int status = 200) {
  JsonDocument doc;
  doc["ok"] = true;
  return json(status, doc);
}

// "" becomes null, as the page expects for "not connected"
template <typename Field>
void setOrNull(Field &&field, const std::string &value) {  // Field: what doc["key"] gives, which creates the key
  if (value.empty()) field = nullptr;
  else field = value;
}

// Reads a JSON text field, including one with a \u0000 in it (which the checks then refuse).
bool textField(JsonVariantConst value, std::string &out) {
  if (!value.is<JsonString>()) return false;
  JsonString s = value.as<JsonString>();
  out.assign(s.c_str(), s.size());
  return true;
}

const char *testName(Test test) {
  switch (test) {
    case Test::Leds: return "leds";
    case Test::Words: return "words";
    case Test::Gif: return "gif";
    case Test::None: break;
  }
  return nullptr;
}

std::string lowerTrimmed(const std::string &text) {
  size_t first = text.find_first_not_of(" \t"), last = text.find_last_not_of(" \t");
  if (first == std::string::npos) return "";
  std::string out = text.substr(first, last - first + 1);
  for (char &c : out) c = (char)std::tolower((unsigned char)c);
  return out;
}

// The value of ?refresh=..., last one wins; anything but "0" and "false" asks for a new scan.
bool wantsRefresh(const std::string &query) {
  std::string value = "0";
  size_t start = 0;
  while (start <= query.size()) {
    size_t end = query.find('&', start);
    if (end == std::string::npos) end = query.size();
    std::string pair = query.substr(start, end - start);
    size_t eq = pair.find('=');
    if (pair.substr(0, eq) == "refresh") value = eq == std::string::npos ? "" : pair.substr(eq + 1);
    start = end + 1;
  }
  return value != "0" && value != "false";
}

struct Route {
  const char *method, *path;
};
const Route ROUTES[] = {
    {"GET", "/api/info"},     {"GET", "/api/status"},     {"GET", "/api/wifi/scan"},
    {"POST", "/api/wifi"},    {"GET", "/api/wifi/state"}, {"POST", "/api/timezone"},
    {"POST", "/api/brightness"}, {"POST", "/api/test"},   {"POST", "/api/setup/finish"},
};

}  // namespace

Api::Api(App &app, Info info, const Asset *assets, size_t assetCount)
    : app_(app), info_(std::move(info)), assets_(assets), assetCount_(assetCount) {}

Response Api::handle(const Request &request, uint32_t nowMs) {
  const std::string &m = request.method;
  if (m != "GET" && m != "HEAD" && m != "POST")
    return error(405, "method_not_allowed", "This address does not take that request.");
  std::string method = m == "HEAD" ? "GET" : m;

  if (request.path.compare(0, 5, "/api/") == 0) return api(method, request, nowMs);

  if (method != "GET") return error(405, "method_not_allowed", "Only GET works here.");
  if (!hostAllowed(request.host, info_.hostname)) {
    // Captive portals and names like clock.fritz.box: the page would load but its API calls would be
    // refused, so send the browser to the address that works.
    Response res;
    res.status = 302;
    res.location = "http://" + request.localAddress + "/";
    return res;
  }
  return page(request);
}

Response Api::page(const Request &request) {
  std::string path = request.path == "/" ? "/index.html" : request.path;
  for (size_t i = 0; i < assetCount_; i++) {
    if (path == assets_[i].path) {
      Response res;
      res.contentType = assets_[i].contentType;
      res.asset = &assets_[i];
      return res;
    }
  }
  Response res;
  res.status = 404;
  res.contentType = "text/plain; charset=utf-8";
  res.body = "Not found";
  return res;
}

Response Api::api(const std::string &method, const Request &request, uint32_t nowMs) {
  // Only names that really point at this clock. Stops DNS rebinding: a page on another site that points
  // its own name at the clock's address would otherwise count as the same site.
  if (!hostAllowed(request.host, info_.hostname))
    return error(403, "bad_host", "Open the clock at http://" + request.localAddress + "/");

  JsonDocument body;
  if (method == "POST") {
    if (request.chunked) return error(411, "length_required", "Send the request with a Content-Length.");
    if (request.contentLength < 0) return error(400, "bad_json", "The request body could not be read.");
    if (request.contentLength > MAX_BODY) return error(413, "too_large", "The request body is too large.");
    if (!request.bodyComplete) return error(400, "bad_json", "The request body was cut short.");
    // A page on another site can POST text/plain without asking first; requiring JSON makes the browser
    // ask (CORS preflight), and the clock never says yes.
    if (lowerTrimmed(request.contentType.substr(0, request.contentType.find(';'))) != JSON_TYPE)
      return error(415, "bad_content_type", "Send the request as application/json.");
  }

  const std::string &path = request.path;
  bool known = false, matched = false;
  for (const Route &route : ROUTES) {
    if (path != route.path) continue;
    known = true;
    matched = matched || method == route.method;
  }
  if (!known) return error(404, "not_found", "There is no such API address.");
  if (!matched) return error(405, "method_not_allowed", "This address does not take that request.");

  if (method == "POST") {
    if (request.body.empty()) {
      body.to<JsonObject>();
    } else if (deserializeJson(body, request.body)) {
      return error(400, "bad_json", "The request body is not valid JSON.");
    } else if (!body.is<JsonObject>()) {
      return error(400, "bad_json", "The request body must be a JSON object.");
    }
  }

  JsonDocument doc;

  if (path == "/api/info") {
    doc["platform"] = "esp32";
    doc["board"] = info_.board;
    doc["hostname"] = info_.hostname;
    doc["ap_ssid"] = info_.apSsid;
    doc["version"] = info_.version;
    JsonArray caps = doc["capabilities"].to<JsonArray>();
    for (const char *cap : {"wifi", "captive_portal", "timezone", "brightness", "tests", "reset_button"}) caps.add(cap);
    doc["mode"] = app_.setupMode() ? "setup" : "normal";
    return json(200, doc);
  }

  if (path == "/api/status") {
    Status s = app_.status(nowMs);
    JsonObject wifi = doc["wifi"].to<JsonObject>();
    setOrNull(wifi["ssid"], s.wifi.connected ? s.wifi.ssid : "");
    setOrNull(wifi["ip"], s.wifi.connected ? s.wifi.ip : "");
    if (s.wifi.connected) wifi["rssi"] = s.wifi.rssi;
    else wifi["rssi"] = nullptr;
    doc["timezone"]["name"] = s.tzName;
    doc["timezone"]["posix"] = s.tzPosix;
    doc["brightness"] = s.brightness;
    doc["uptime"] = s.uptimeSeconds;
    doc["time"] = s.time;
    JsonArray face = doc["face"].to<JsonArray>();
    for (const FaceWord &w : s.face) {
      char color[8];
      std::snprintf(color, sizeof color, "#%06x", (unsigned)(w.rgb & 0xFFFFFF));
      JsonObject item = face.add<JsonObject>();
      item["word"] = w.word;
      item["color"] = color;
    }
    doc["test"] = testName(s.test);  // null when no test runs
    return json(200, doc);
  }

  if (path == "/api/wifi/scan") {
    std::vector<Network> networks;
    if (!app_.scan(wantsRefresh(request.query), nowMs, networks)) {
      doc["status"] = "scanning";
      return json(200, doc);
    }
    doc["status"] = "done";
    JsonArray list = doc["networks"].to<JsonArray>();
    for (const Network &net : networks) {
      if (!validSsid(net.ssid)) continue;  // a name that is not text could not be shown, or sent back to join
      JsonObject item = list.add<JsonObject>();
      item["ssid"] = net.ssid;
      item["rssi"] = net.rssi;
      item["secure"] = net.secure;
    }
    return json(200, doc);
  }

  if (path == "/api/wifi/state") {
    WifiState state = app_.wifiState();
    static const char *const names[] = {"idle", "connecting", "connected", "failed"};
    doc["state"] = names[int(state.phase)];
    setOrNull(doc["ssid"], state.ssid);
    setOrNull(doc["ip"], state.ip);
    return json(200, doc);
  }

  if (path == "/api/wifi") {
    std::string ssid, password;
    if (!textField(body["ssid"], ssid) || !validSsid(ssid)) return error(400, "bad_value", "Enter the network name.");
    if ((!body["password"].isUnbound() && !textField(body["password"], password)) || !validPassword(password))
      return error(400, "bad_value", "The password must be empty (open network) or 8 to 63 characters.");
    if (!app_.changeWifi(ssid, password, nowMs))
      return error(409, "busy", "The clock is still trying the last network. Wait a moment.");
    return ok(202);
  }

  if (path == "/api/timezone") {
    std::string name, posix;
    if (!textField(body["name"], name) || !textField(body["posix"], posix) || !app_.setTimezone(name, posix))
      return error(400, "bad_timezone", "Pick a time zone from the list.");
    return ok();
  }

  if (path == "/api/brightness") {
    JsonVariantConst value = body["value"];
    // A whole number only: not 50.5, not "50", not true
    if (!value.is<long>() || value.is<bool>() || !app_.setBrightness(value.as<long>()))
      return error(400, "bad_value", "Brightness must be a whole number from 5 to 100.");
    return ok();
  }

  if (path == "/api/test") {
    std::string name;
    if (!textField(body["name"], name) || !app_.runTest(name))
      return error(400, "bad_test", "Pick leds, words, gif or resume.");
    return ok();
  }

  app_.finishSetup(nowMs);  // /api/setup/finish
  return ok();
}

}  // namespace wc
