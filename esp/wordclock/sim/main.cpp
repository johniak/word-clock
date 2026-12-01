// The clock without the chip: the same app, API and page as the firmware, on pretend LEDs and a pretend
// radio, behind a small HTTP server. For development and for tools/api_contract_test.py.
//
//   pio run -e sim && .pio/build/sim/program [port] [address] [--setup]   (default: 8081 on 127.0.0.1)
//
// --setup starts it as a clock with no network, in setup mode, as if a phone were on its setup network.
//
// The pretend Wi-Fi behaves like the Raspberry Pi's development mode: the same five networks, and any
// password of 8 or more characters works unless it contains "wrong".
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <string>
#include <thread>
#include <vector>

#include "api.h"
#include "app.h"
#include "fakes.h"
#include "version.h"
#include "web_assets.h"

namespace {

const int BODY_SECONDS = 5;       // a body that stops arriving is given up on after this long
const size_t MAX_HEADERS = 16384;
const size_t MAX_DRAIN = 1 << 20;  // how much of a refused body is still read, so the answer gets through

uint32_t nowMs() {
  static const auto start = std::chrono::steady_clock::now();
  return uint32_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count());
}

struct HostPlatform : wc::Platform {
  bool localTime(int &hour24, int &minute) override {
    time_t now = time(nullptr);
    struct tm local;
    localtime_r(&now, &local);
    hour24 = local.tm_hour;
    minute = local.tm_min;
    return true;
  }
  void applyTimezone(const std::string &posix) override {
    setenv("TZ", posix.c_str(), 1);
    tzset();
  }
};

std::string lower(std::string text) {
  for (char &c : text) c = (char)tolower((unsigned char)c);
  return text;
}

std::string trim(const std::string &text) {
  size_t first = text.find_first_not_of(" \t\r"), last = text.find_last_not_of(" \t\r");
  return first == std::string::npos ? "" : text.substr(first, last - first + 1);
}

const char *reason(int status) {
  switch (status) {
    case 200: return "OK";
    case 202: return "Accepted";
    case 302: return "Found";
    case 400: return "Bad Request";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 409: return "Conflict";
    case 411: return "Length Required";
    case 413: return "Payload Too Large";
    case 415: return "Unsupported Media Type";
  }
  return "Error";
}

void sendAll(int fd, const char *data, size_t length) {
  while (length > 0) {
    ssize_t sent = send(fd, data, length, 0);
    if (sent <= 0) return;
    data += sent;
    length -= size_t(sent);
  }
}

// Reads one request, answers it and closes the connection.
void serve(int fd, wc::Api *api) {
  struct timeval timeout = {BODY_SECONDS, 0};
  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout);

  std::string data;
  size_t headEnd;
  char buffer[4096];
  while ((headEnd = data.find("\r\n\r\n")) == std::string::npos && data.size() < MAX_HEADERS) {
    ssize_t got = recv(fd, buffer, sizeof buffer, 0);
    if (got <= 0) break;
    data.append(buffer, size_t(got));
  }
  if (headEnd == std::string::npos) {
    close(fd);
    return;
  }

  std::string head = data.substr(0, headEnd), rest = data.substr(headEnd + 4);
  size_t lineEnd = head.find("\r\n");
  std::string requestLine = head.substr(0, lineEnd);
  std::map<std::string, std::string> headers;
  for (size_t at = lineEnd; at != std::string::npos && at < head.size();) {
    size_t next = head.find("\r\n", at + 2);
    std::string line = head.substr(at + 2, next == std::string::npos ? std::string::npos : next - at - 2);
    size_t colon = line.find(':');
    if (colon != std::string::npos) headers[lower(trim(line.substr(0, colon)))] = trim(line.substr(colon + 1));
    at = next;
  }

  wc::Request req;
  size_t space1 = requestLine.find(' '), space2 = requestLine.rfind(' ');
  req.method = requestLine.substr(0, space1);
  std::string target = space1 == std::string::npos || space2 <= space1 ? "" : requestLine.substr(space1 + 1, space2 - space1 - 1);
  size_t question = target.find('?');
  req.path = target.substr(0, question);
  req.query = question == std::string::npos ? "" : target.substr(question + 1);
  req.host = headers["host"];
  req.contentType = headers["content-type"];
  req.chunked = headers.count("transfer-encoding") > 0;

  struct sockaddr_in local;
  socklen_t localSize = sizeof local;
  getsockname(fd, (struct sockaddr *)&local, &localSize);
  char ip[INET_ADDRSTRLEN];
  inet_ntop(AF_INET, &local.sin_addr, ip, sizeof ip);
  int port = ntohs(local.sin_port);
  req.localAddress = port == 80 ? std::string(ip) : std::string(ip) + ":" + std::to_string(port);

  if (headers.count("content-length")) {
    const std::string &text = headers["content-length"];
    bool digits = !text.empty() && text.size() <= 9 && text.find_first_not_of("0123456789") == std::string::npos;
    req.contentLength = digits ? std::stol(text) : -1;
  }
  if (req.contentLength > 0 && !req.chunked) {
    // A body the API will refuse for its size is still read (and dropped), or closing the socket with
    // unread data would reset the connection before the client has seen the answer.
    size_t want = std::min(size_t(req.contentLength), MAX_DRAIN);
    while (rest.size() < want) {
      ssize_t got = recv(fd, buffer, sizeof buffer, 0);
      if (got <= 0) break;
      rest.append(buffer, size_t(got));
    }
    req.bodyComplete = rest.size() >= want;
    if (req.contentLength <= wc::MAX_BODY) req.body = rest.substr(0, size_t(req.contentLength));
  }

  wc::Response res = api->handle(req, nowMs());

  const char *body = res.asset ? (const char *)res.asset->data : res.body.data();
  size_t length = res.asset ? res.asset->length : res.body.size();
  std::string out = "HTTP/1.1 " + std::to_string(res.status) + " " + reason(res.status) + "\r\n";
  if (!res.contentType.empty()) out += "Content-Type: " + res.contentType + "\r\n";
  if (res.asset) out += "Content-Encoding: gzip\r\n";
  if (!res.location.empty()) out += "Location: " + res.location + "\r\n";
  out += std::string("Cache-Control: ") + (res.status == 302 ? "no-store" : "no-cache") + "\r\n";
  out += "Content-Length: " + std::to_string(length) + "\r\nConnection: close\r\n\r\n";
  sendAll(fd, out.data(), out.size());
  if (req.method != "HEAD") sendAll(fd, body, length);
  shutdown(fd, SHUT_WR);
  close(fd);
}

}  // namespace

int main(int argc, char **argv) {
  std::vector<const char *> args;
  bool setup = false;
  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--setup") == 0) setup = true;
    else args.push_back(argv[i]);
  }
  int port = args.size() > 0 ? atoi(args[0]) : 8081;
  const char *address = args.size() > 1 ? args[1] : "127.0.0.1";
  signal(SIGPIPE, SIG_IGN);

  static FakeDisplay display;
  static FakeRadio radio;
  static MemoryStore store;
  static HostPlatform platform;
  radio.networks = {{"Kowalscy-5G", "", -52, true}, {"Kowalscy", "", -61, true}, {"UPC2491773", "", -70, true},
                    {"Pracownia", "", -74, true}, {"FreeCafe", "", -81, false}};
  for (const auto &n : radio.networks) radio.scanResults.push_back({n.ssid, n.rssi, n.secure});
  radio.accepts = [](const std::string &ssid, const std::string &password) {
    bool open = ssid == "FreeCafe";
    return open || (password.size() >= 8 && password.find("wrong") == std::string::npos);
  };
  wc::Settings defaults{"Kowalscy-5G", "development", "Europe/Warsaw", "CET-1CEST,M3.5.0,M10.5.0/3", 100};
  if (setup) defaults.ssid = defaults.password = "";
  radio.apClients = 1;  // a phone is on the setup network whenever it is open

  srand((unsigned)time(nullptr));
  static wc::App app(display, radio, store, platform, nullptr, defaults,
                     [] { return wc::COLORS[rand() % wc::COLOR_COUNT]; });
  static wc::Api api(app, wc::Info{"ESP32 simulator", "wordclock-sim", "WordClock-SIM", WC_VERSION}, WEB_ASSETS,
                     WEB_ASSET_COUNT);
  app.setupNetworkName("WordClock-SIM");
  app.begin(nowMs());
  std::thread([] {
    while (true) {
      uint32_t now = nowMs();
      radio.now = now;  // the pretend radio is only ever used from this thread, as on the chip
      app.loopStep(now);
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
  }).detach();

  int listener = socket(AF_INET, SOCK_STREAM, 0);
  int yes = 1;
  setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
  struct sockaddr_in addr = {};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(uint16_t(port));
  if (inet_pton(AF_INET, address, &addr.sin_addr) != 1 || bind(listener, (struct sockaddr *)&addr, sizeof addr) != 0 ||
      listen(listener, 16) != 0) {
    perror("cannot listen");
    return 1;
  }
  printf("Word clock simulator at http://%s:%d/\n", strcmp(address, "0.0.0.0") == 0 ? "localhost" : address, port);
  fflush(stdout);

  while (true) {
    int fd = accept(listener, nullptr, nullptr);
    if (fd < 0) continue;
    std::thread(serve, fd, &api).detach();
  }
}
