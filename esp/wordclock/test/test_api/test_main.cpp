#include <unity.h>
#include <ArduinoJson.h>

#include "api.h"
#include "expect.h"
#include "fakes.h"

using namespace wc;

void setUp() {}
void tearDown() {}

static const uint8_t INDEX_GZ[] = {0x1f, 0x8b, 0x08, 0x01};
static const uint8_t APP_GZ[] = {0x1f, 0x8b, 0x08, 0x02, 0x03};
static const Asset ASSETS[] = {
    {"/index.html", "text/html; charset=utf-8", INDEX_GZ, sizeof INDEX_GZ},
    {"/app.js", "text/javascript; charset=utf-8", APP_GZ, sizeof APP_GZ},
};

struct ApiRig : ClockRig {
  Api api{app, Info{"ESP32", "wordclock-3fa2", "WordClock-3FA2", "1.0.0"}, ASSETS, 2};
  JsonDocument json;  // the body of the last answer

  explicit ApiRig(const Settings &d = ClockRig::home()) : ClockRig(0, d) {
    app.setupNetworkName("WordClock-3FA2");
    start();
  }

  Response send(Request req) {
    Response res = api.handle(req, now);
    json.clear();
    if (res.contentType == "application/json") {
      TEST_ASSERT_FALSE_MESSAGE(deserializeJson(json, res.body), res.body.c_str());
    }
    return res;
  }
  Response get(const std::string &path, const std::string &host = "192.168.1.50") {
    Request req;
    req.method = "GET";
    size_t q = path.find('?');
    req.path = path.substr(0, q);
    req.query = q == std::string::npos ? "" : path.substr(q + 1);
    req.host = host;
    req.localAddress = "192.168.1.50";
    return send(req);
  }
  Request posting(const std::string &path, const std::string &body) {
    Request req;
    req.method = "POST";
    req.path = path;
    req.host = "192.168.1.50";
    req.localAddress = "192.168.1.50";
    req.contentType = "application/json";
    req.body = body;
    req.contentLength = long(body.size());
    return req;
  }
  Response post(const std::string &path, const std::string &body) { return send(posting(path, body)); }

  void expectError(const Response &res, int status, const char *code) {
    TEST_ASSERT_EQUAL(status, res.status);
    TEST_ASSERT_EQUAL_STRING("application/json", res.contentType.c_str());
    TEST_ASSERT_EQUAL_STRING(code, json["error"] | "(none)");
    TEST_ASSERT_TRUE_MESSAGE(std::string(json["message"] | "").size() > 5, "an error needs a message");
  }
  void expectOk(const Response &res, int status = 200) {
    TEST_ASSERT_EQUAL_MESSAGE(status, res.status, res.body.c_str());
    TEST_ASSERT_EQUAL_STRING("{\"ok\":true}", res.body.c_str());
  }
};

void test_info() {
  ApiRig r;
  Response res = r.get("/api/info");
  TEST_ASSERT_EQUAL(200, res.status);
  TEST_ASSERT_EQUAL_STRING("esp32", r.json["platform"]);
  TEST_ASSERT_EQUAL_STRING("ESP32", r.json["board"]);
  TEST_ASSERT_EQUAL_STRING("wordclock-3fa2", r.json["hostname"]);
  TEST_ASSERT_EQUAL_STRING("WordClock-3FA2", r.json["ap_ssid"]);
  TEST_ASSERT_EQUAL_STRING("1.0.0", r.json["version"]);
  TEST_ASSERT_EQUAL_STRING("normal", r.json["mode"]);
  Strings caps;
  for (JsonVariant c : r.json["capabilities"].as<JsonArray>()) caps.push_back(c.as<std::string>());
  EXPECT_WORDS("wifi captive_portal timezone brightness tests reset_button", caps);
}

void test_status() {
  ApiRig r;
  Response res = r.get("/api/status");
  TEST_ASSERT_EQUAL(200, res.status);
  TEST_ASSERT_EQUAL_STRING("Home", r.json["wifi"]["ssid"]);
  TEST_ASSERT_EQUAL_STRING("192.168.1.41", r.json["wifi"]["ip"]);
  TEST_ASSERT_TRUE(r.json["wifi"]["rssi"].is<int>());
  TEST_ASSERT_EQUAL(-50, r.json["wifi"]["rssi"].as<int>());
  TEST_ASSERT_EQUAL_STRING("Europe/Warsaw", r.json["timezone"]["name"]);
  TEST_ASSERT_EQUAL_STRING("CET-1CEST,M3.5.0,M10.5.0/3", r.json["timezone"]["posix"]);
  TEST_ASSERT_TRUE(r.json["brightness"].is<int>());
  TEST_ASSERT_EQUAL(100, r.json["brightness"].as<int>());
  TEST_ASSERT_EQUAL(3, r.json["uptime"].as<int>());
  TEST_ASSERT_EQUAL_STRING("13:05", r.json["time"]);
  TEST_ASSERT_EQUAL(6, r.json["face"].size());
  TEST_ASSERT_EQUAL_STRING("IT", r.json["face"][0]["word"]);
  TEST_ASSERT_EQUAL_STRING("#ff0000", r.json["face"][0]["color"]);  // lowercase, six digits
  TEST_ASSERT_EQUAL_STRING("#0000ff", r.json["face"][2]["color"]);
  TEST_ASSERT_TRUE(r.json["test"].isNull());
  TEST_ASSERT_TRUE(res.body.find("\"test\":null") != std::string::npos);
}

void test_status_when_offline_and_during_a_test() {
  ApiRig r;
  r.radio.networks.clear();
  r.app.changeWifi("Gone", "whatever1", r.now);  // drops the link for good
  r.run(60000, 100);
  r.app.runTest("leds");
  Response res = r.get("/api/status");
  TEST_ASSERT_TRUE(r.json["wifi"]["ssid"].isNull());
  TEST_ASSERT_TRUE(r.json["wifi"]["ip"].isNull());
  TEST_ASSERT_TRUE(r.json["wifi"]["rssi"].isNull());
  TEST_ASSERT_TRUE(res.body.find("\"ssid\":null") != std::string::npos);
  TEST_ASSERT_EQUAL_STRING("leds", r.json["test"]);
  r.app.runTest("gif");
  r.get("/api/status");
  TEST_ASSERT_EQUAL_STRING("gif", r.json["test"]);
}

void test_brightness() {
  ApiRig r;
  r.expectOk(r.post("/api/brightness", "{\"value\": 37}"));
  r.get("/api/status");
  TEST_ASSERT_EQUAL(37, r.json["brightness"].as<int>());
  for (const char *bad : {"{\"value\":0}", "{\"value\":4}", "{\"value\":101}", "{\"value\":\"50\"}", "{\"value\":50.5}",
                          "{\"value\":true}", "{\"value\":null}", "{}", "{\"value\":[50]}", "{\"value\":99999999999999999999}",
                          "{\"value\":-50}", ""}) {
    Response res = r.post("/api/brightness", bad);
    r.expectError(res, 400, "bad_value");
  }
  r.get("/api/status");
  TEST_ASSERT_EQUAL(37, r.json["brightness"].as<int>());
}

void test_bad_json() {
  ApiRig r;
  for (const char *bad : {"abc", "[1,2]", "\"text\"", "42", "{\"value\":", "null", "{\"value\" 20}"})
    r.expectError(r.post("/api/brightness", bad), 400, "bad_json");

  Request req = r.posting("/api/brightness", "{\"value\":20}");
  req.contentLength = -1;  // "Content-Length: abc" or a negative one
  r.expectError(r.send(req), 400, "bad_json");

  req = r.posting("/api/brightness", "{\"val");
  req.contentLength = 12;
  req.bodyComplete = false;  // the body stopped arriving
  r.expectError(r.send(req), 400, "bad_json");
  r.get("/api/status");
  TEST_ASSERT_EQUAL(100, r.json["brightness"].as<int>());
}

void test_too_large() {
  ApiRig r;
  Request req = r.posting("/api/brightness", "{\"value\":20}");
  req.contentLength = 4097;
  r.expectError(r.send(req), 413, "too_large");
  std::string padded = "{\"value\":20,\"pad\":\"" + std::string(4096 - 21, 'x') + "\"}";
  TEST_ASSERT_EQUAL(4096, padded.size());
  r.expectOk(r.post("/api/brightness", padded));  // exactly 4 KB is fine
}

void test_length_required() {
  ApiRig r;
  Request req = r.posting("/api/brightness", "{\"value\":20}");
  req.chunked = true;
  r.expectError(r.send(req), 411, "length_required");
}

void test_bad_content_type() {
  ApiRig r;
  for (const char *type : {"text/plain", "", "application/x-www-form-urlencoded", "multipart/form-data", "application/jsonx"}) {
    Request req = r.posting("/api/brightness", "{\"value\":20}");
    req.contentType = type;
    r.expectError(r.send(req), 415, "bad_content_type");
  }
  for (const char *type : {"application/json; charset=utf-8", "Application/JSON", " application/json ;charset=UTF-8"}) {
    Request req = r.posting("/api/brightness", "{\"value\":20}");
    req.contentType = type;
    r.expectOk(r.send(req));
  }
  r.get("/api/status");
  TEST_ASSERT_EQUAL(20, r.json["brightness"].as<int>());
}

void test_not_found_and_method_not_allowed() {
  ApiRig r;
  r.expectError(r.get("/api/nope"), 404, "not_found");
  r.expectError(r.get("/api/"), 404, "not_found");
  r.expectError(r.post("/api/nope", "{}"), 404, "not_found");
  r.expectError(r.get("/api/brightness"), 405, "method_not_allowed");
  r.expectError(r.post("/api/status", "{}"), 405, "method_not_allowed");
  for (const char *method : {"PUT", "DELETE", "PATCH", "OPTIONS"}) {
    Request req = r.posting("/api/brightness", "{\"value\":20}");
    req.method = method;
    r.expectError(r.send(req), 405, "method_not_allowed");
    req.path = "/";
    r.expectError(r.send(req), 405, "method_not_allowed");
  }
  r.expectError(r.post("/", "{}"), 405, "method_not_allowed");
  r.get("/api/status");
  TEST_ASSERT_EQUAL(100, r.json["brightness"].as<int>());
}

void test_bad_host() {
  ApiRig r;
  Response res = r.get("/api/info", "evil.example");
  r.expectError(res, 403, "bad_host");
  TEST_ASSERT_EQUAL_STRING("Open the clock at http://192.168.1.50/", r.json["message"]);
  Request req = r.posting("/api/brightness", "{\"value\":20}");
  req.host = "evil.example";
  r.expectError(r.send(req), 403, "bad_host");
  r.get("/api/status");
  TEST_ASSERT_EQUAL(100, r.json["brightness"].as<int>());
  for (const char *host : {"wordclock-3fa2.local", "WORDCLOCK-3FA2.local.", "192.168.1.50:80", "localhost"})
    TEST_ASSERT_EQUAL_MESSAGE(200, r.get("/api/info", host).status, host);
}

void test_foreign_host_page_redirects() {
  ApiRig r;
  Response res = r.get("/", "captive.apple.com");
  TEST_ASSERT_EQUAL(302, res.status);
  TEST_ASSERT_EQUAL_STRING("http://192.168.1.50/", res.location.c_str());
  TEST_ASSERT_NULL(res.asset);
  res = r.get("/hotspot-detect.html", "captive.apple.com");
  TEST_ASSERT_EQUAL(302, res.status);

  Request req;  // the simulator listens on another port
  req.method = "GET";
  req.path = "/";
  req.host = "clock.fritz.box";
  req.localAddress = "127.0.0.1:8081";
  TEST_ASSERT_EQUAL_STRING("http://127.0.0.1:8081/", r.send(req).location.c_str());
}

void test_wifi() {
  ApiRig r;
  for (const std::string &bad : {std::string("{}"), std::string("{\"ssid\":\"\",\"password\":\"\"}"),
                                 "{\"ssid\":\"" + std::string(33, 'a') + "\",\"password\":\"12345678\"}",
                                 std::string("{\"ssid\":\"Cafe\",\"password\":\"1234567\"}"),
                                 "{\"ssid\":\"Cafe\",\"password\":\"" + std::string(64, 'x') + "\"}",
                                 std::string("{\"ssid\":\"Ca\\nfe\",\"password\":\"12345678\"}"),
                                 std::string("{\"ssid\":\"Ca\\u0000fe\",\"password\":\"12345678\"}"),
                                 std::string("{\"ssid\":\"Cafe\",\"password\":\"1234\\t5678\"}"),
                                 std::string("{\"ssid\":42,\"password\":\"12345678\"}"),
                                 std::string("{\"ssid\":\"Cafe\",\"password\":12345678}"),
                                 std::string("{\"ssid\":\"Cafe\",\"password\":null}")})
    r.expectError(r.post("/api/wifi", bad), 400, "bad_value");
  r.get("/api/wifi/state");
  TEST_ASSERT_EQUAL_STRING("idle", r.json["state"]);
  TEST_ASSERT_TRUE(r.json["ssid"].isNull());
  TEST_ASSERT_TRUE(r.json["ip"].isNull());

  r.expectOk(r.post("/api/wifi", "{\"ssid\":\"Cafe\",\"password\":\"kawa12345\"}"), 202);
  r.get("/api/wifi/state");
  TEST_ASSERT_EQUAL_STRING("connecting", r.json["state"]);
  TEST_ASSERT_EQUAL_STRING("Cafe", r.json["ssid"]);
  TEST_ASSERT_TRUE(r.json["ip"].isNull());
  r.expectError(r.post("/api/wifi", "{\"ssid\":\"Free\"}"), 409, "busy");
  r.run(4000);
  r.get("/api/wifi/state");
  TEST_ASSERT_EQUAL_STRING("connected", r.json["state"]);
  TEST_ASSERT_EQUAL_STRING("192.168.1.42", r.json["ip"]);

  r.expectOk(r.post("/api/wifi", "{\"ssid\":\"Free\"}"), 202);  // an open network needs no password field
  r.run(4000);
  r.expectOk(r.post("/api/wifi", "{\"ssid\":\"Cafe\",\"password\":\"wrong-password\"}"), 202);
  r.run(40000, 100);
  r.get("/api/wifi/state");
  TEST_ASSERT_EQUAL_STRING("failed", r.json["state"]);
  TEST_ASSERT_EQUAL_STRING("Cafe", r.json["ssid"]);
}

void test_scan() {
  ApiRig r;
  Response res = r.get("/api/wifi/scan");
  TEST_ASSERT_EQUAL(200, res.status);
  TEST_ASSERT_EQUAL_STRING("scanning", r.json["status"]);
  TEST_ASSERT_TRUE(r.json["networks"].isNull());
  r.run(2500);
  r.get("/api/wifi/scan");
  TEST_ASSERT_EQUAL_STRING("done", r.json["status"]);
  TEST_ASSERT_EQUAL(3, r.json["networks"].size());
  TEST_ASSERT_EQUAL_STRING("Home", r.json["networks"][0]["ssid"]);
  TEST_ASSERT_EQUAL(-50, r.json["networks"][0]["rssi"].as<int>());
  TEST_ASSERT_TRUE(r.json["networks"][0]["secure"].as<bool>());
  TEST_ASSERT_TRUE(r.json["networks"][2]["secure"].is<bool>());
  TEST_ASSERT_FALSE(r.json["networks"][2]["secure"].as<bool>());

  for (const char *path : {"/api/wifi/scan?refresh=0", "/api/wifi/scan?refresh=false", "/api/wifi/scan?other=1"}) {
    r.get(path);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("done", r.json["status"], path);
  }
  for (const char *path : {"/api/wifi/scan?refresh=1", "/api/wifi/scan?x=1&refresh=true", "/api/wifi/scan?refresh",
                           "/api/wifi/scan?refresh=0&refresh=1"}) {
    r.get(path);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("scanning", r.json["status"], path);
    r.run(2500);
    r.get("/api/wifi/scan");
    TEST_ASSERT_EQUAL_STRING("done", r.json["status"]);
  }
  TEST_ASSERT_EQUAL(5, r.radio.scans);
}

void test_scan_with_awkward_names() {
  ApiRig r;
  r.radio.scanResults = {{"Caf\xc3\xa9 \"Pod \\ Lip\xc4\x85\"", -40, true}, {"<script>", -45, false}, {"bad\xff" "bytes", -50, true}};
  r.get("/api/wifi/scan");
  r.run(2500);
  r.get("/api/wifi/scan");  // the answer must still be valid JSON
  TEST_ASSERT_EQUAL_STRING("Caf\xc3\xa9 \"Pod \\ Lip\xc4\x85\"", r.json["networks"][0]["ssid"]);
  TEST_ASSERT_EQUAL_STRING("<script>", r.json["networks"][1]["ssid"]);
  TEST_ASSERT_EQUAL(2, r.json["networks"].size());  // a name that is not text cannot be shown or sent back
}

void test_timezone() {
  ApiRig r;
  r.expectOk(r.post("/api/timezone", "{\"name\":\"Europe/Lisbon\",\"posix\":\"WET0WEST,M3.5.0/1,M10.5.0\"}"));
  r.get("/api/status");
  TEST_ASSERT_EQUAL_STRING("Europe/Lisbon", r.json["timezone"]["name"]);
  TEST_ASSERT_EQUAL_STRING("WET0WEST,M3.5.0/1,M10.5.0", r.json["timezone"]["posix"]);
  std::string longZone = "CET-1CEST,M3.5.0,M10.5.0/3";
  while (longZone.size() < 65) longZone = "A" + longZone;
  for (const std::string &bad : {std::string("{\"name\":\"Mars/Base\",\"posix\":\"not a zone\"}"),
                                 "{\"name\":\"Europe/Warsaw\",\"posix\":\"" + longZone + "\"}",
                                 std::string("{\"posix\":\"JST-9\"}"), std::string("{\"name\":\"Asia/Tokyo\"}"),
                                 std::string("{\"name\":\"\",\"posix\":\"JST-9\"}"), std::string("{\"name\":5,\"posix\":\"JST-9\"}"),
                                 std::string("{\"name\":\"Asia/Tokyo\",\"posix\":9}"), std::string("{}"),
                                 std::string("{\"name\":\"Asia\\nTokyo\",\"posix\":\"JST-9\"}")})
    r.expectError(r.post("/api/timezone", bad), 400, "bad_timezone");
  r.get("/api/status");
  TEST_ASSERT_EQUAL_STRING("Europe/Lisbon", r.json["timezone"]["name"]);
}

void test_tests() {
  ApiRig r;
  for (const char *name : {"leds", "words", "gif"}) {
    r.expectOk(r.post("/api/test", std::string("{\"name\":\"") + name + "\"}"));
    r.get("/api/status");
    TEST_ASSERT_EQUAL_STRING(name, r.json["test"]);
  }
  r.expectOk(r.post("/api/test", "{\"name\":\"resume\"}"));
  r.get("/api/status");
  TEST_ASSERT_TRUE(r.json["test"].isNull());
  for (const char *bad : {"{\"name\":\"disco\"}", "{}", "{\"name\":5}", "{\"name\":\"\"}", "{\"name\":\"LEDS\"}"})
    r.expectError(r.post("/api/test", bad), 400, "bad_test");
}

void test_setup_finish() {
  ApiRig r;
  r.expectOk(r.post("/api/setup/finish", "{}"));
  r.expectOk(r.post("/api/setup/finish", ""));
}

void test_static() {
  ApiRig r;
  Response res = r.get("/");
  TEST_ASSERT_EQUAL(200, res.status);
  TEST_ASSERT_EQUAL_PTR(&ASSETS[0], res.asset);
  res = r.get("/index.html");
  TEST_ASSERT_EQUAL_PTR(&ASSETS[0], res.asset);
  res = r.get("/app.js?v=3");
  TEST_ASSERT_EQUAL(200, res.status);
  TEST_ASSERT_EQUAL_PTR(&ASSETS[1], res.asset);
  for (const char *path : {"/nope", "/../etc/passwd", "/%2e%2e/etc/passwd", "/app.js/", "//app.js", "/APP.JS", "", "/api"}) {
    res = r.get(path);
    TEST_ASSERT_EQUAL_MESSAGE(404, res.status, path);
    TEST_ASSERT_NULL(res.asset);
    TEST_ASSERT_EQUAL_STRING("text/plain; charset=utf-8", res.contentType.c_str());
    TEST_ASSERT_EQUAL_STRING("Not found", res.body.c_str());
  }
}

void test_head_is_get() {
  ApiRig r;
  Request req;
  req.method = "HEAD";
  req.path = "/api/info";
  req.host = "192.168.1.50";
  req.localAddress = "192.168.1.50";
  TEST_ASSERT_EQUAL(200, r.send(req).status);
  req.path = "/";
  TEST_ASSERT_EQUAL_PTR(&ASSETS[0], r.send(req).asset);
  req.path = "/api/brightness";
  r.expectError(r.send(req), 405, "method_not_allowed");
}

void test_info_reports_setup_mode() {
  ApiRig r(ClockRig::noNetwork());
  r.get("/api/info");
  TEST_ASSERT_EQUAL_STRING("setup", r.json["mode"]);
}

void test_setup_finish_closes_the_setup_network() {
  ApiRig r(ClockRig::noNetwork());
  r.radio.apClients = 1;  // the phone doing the setup
  r.expectOk(r.post("/api/wifi", "{\"ssid\":\"Cafe\",\"password\":\"kawa12345\"}"), 202);
  r.run(5000);
  r.get("/api/wifi/state");
  TEST_ASSERT_EQUAL_STRING("connected", r.json["state"]);
  r.get("/api/info");
  TEST_ASSERT_EQUAL_STRING("setup", r.json["mode"]);
  r.expectOk(r.post("/api/setup/finish", "{}"));
  r.run(4000);
  r.get("/api/info");
  TEST_ASSERT_EQUAL_STRING("normal", r.json["mode"]);
  TEST_ASSERT_FALSE(r.radio.apOpen);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_info);
  RUN_TEST(test_status);
  RUN_TEST(test_status_when_offline_and_during_a_test);
  RUN_TEST(test_brightness);
  RUN_TEST(test_bad_json);
  RUN_TEST(test_too_large);
  RUN_TEST(test_length_required);
  RUN_TEST(test_bad_content_type);
  RUN_TEST(test_not_found_and_method_not_allowed);
  RUN_TEST(test_bad_host);
  RUN_TEST(test_foreign_host_page_redirects);
  RUN_TEST(test_wifi);
  RUN_TEST(test_scan);
  RUN_TEST(test_scan_with_awkward_names);
  RUN_TEST(test_timezone);
  RUN_TEST(test_tests);
  RUN_TEST(test_setup_finish);
  RUN_TEST(test_static);
  RUN_TEST(test_head_is_get);
  RUN_TEST(test_info_reports_setup_mode);
  RUN_TEST(test_setup_finish_closes_the_setup_network);
  return UNITY_END();
}
