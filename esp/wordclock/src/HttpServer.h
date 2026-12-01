// The chip's web server: hands every request to the clock's API (lib/clockcore/src/api.h) and sends
// back what it answers. No routes of its own.
#pragma once
#include <ESPAsyncWebServer.h>

#include "api.h"

class HttpServer {
 public:
  explicit HttpServer(wc::Api &api) : api_(api), server_(80) {}
  void begin();

 private:
  static void collectBody(AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total);
  void answer(AsyncWebServerRequest *request);

  wc::Api &api_;
  AsyncWebServer server_;
};
