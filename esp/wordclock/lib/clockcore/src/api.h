// The clock's web API and page, as a function from a request to an answer.
// It knows nothing about sockets: the chip's web server and the simulator both feed it.
// Contract: docs/superpowers/specs/2026-11-28-web-interface-design.md
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

#include "app.h"

namespace wc {

constexpr long MAX_BODY = 4096;

struct Asset {  // one file of the web page, gzipped
  const char *path;  // "/index.html"
  const char *contentType;
  const uint8_t *data;
  size_t length;
};

struct Info {
  std::string board, hostname, apSsid, version;
};

struct Request {
  std::string method;        // as sent: "GET", "POST", "PUT", ...
  std::string path;          // without the query
  std::string query;         // after the "?", may be empty
  std::string host;          // the Host header
  std::string contentType;   // the Content-Type header
  std::string body;
  std::string localAddress;  // where the request came in: "192.168.1.50", or "127.0.0.1:8081" off port 80
  bool chunked = false;      // sent with Transfer-Encoding instead of a length
  bool bodyComplete = true;  // false: the body stopped arriving
  long contentLength = 0;    // -1: the header is not a non-negative number
};

struct Response {
  int status = 200;
  std::string contentType;
  std::string body;
  std::string location;          // set on a redirect
  const Asset *asset = nullptr;  // set when the answer is a file of the page (send it with Content-Encoding: gzip)
};

class Api {
 public:
  Api(App &app, Info info, const Asset *assets, size_t assetCount);
  Response handle(const Request &request, uint32_t nowMs);

 private:
  Response api(const std::string &method, const Request &request, uint32_t nowMs);
  Response page(const Request &request);

  App &app_;
  Info info_;
  const Asset *assets_;
  size_t assetCount_;
};

}  // namespace wc
