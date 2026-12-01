#include "HttpServer.h"

#include <cstdlib>
#include <cstring>

namespace {

// A request's body while it arrives. It hangs on the request itself (_tempObject, which the library
// frees with the request), so two requests arriving at once never share a buffer.
struct Body {
  size_t received;
  char bytes[1];  // as long as the Content-Length says
};

}  // namespace

void HttpServer::begin() {
  server_.onRequestBody(collectBody);
  server_.onNotFound([this](AsyncWebServerRequest *request) { answer(request); });
  server_.begin();
}

// Runs for each piece of a body, before answer(). Bodies the API will refuse anyway are not kept.
void HttpServer::collectBody(AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total) {
  if (total == 0 || total > size_t(wc::MAX_BODY) || request->hasHeader("Transfer-Encoding")) return;
  if (index == 0 && request->_tempObject == nullptr) {
    Body *fresh = (Body *)malloc(sizeof(Body) + total);
    if (fresh == nullptr) return;
    fresh->received = 0;
    request->_tempObject = fresh;
  }
  Body *body = (Body *)request->_tempObject;
  if (body == nullptr || index != body->received || index + len > total) return;  // a piece out of order
  memcpy(body->bytes + index, data, len);
  body->received = index + len;
}

void HttpServer::answer(AsyncWebServerRequest *request) {
  wc::Request req;
  req.method = request->methodToString();
  req.path = request->url().c_str();
  for (size_t i = 0; i < request->params(); i++) {  // the library has already taken the query apart
    const AsyncWebParameter *param = request->getParam(i);
    if (param->isPost() || param->isFile()) continue;
    if (!req.query.empty()) req.query += '&';
    req.query += param->name().c_str();
    req.query += '=';
    req.query += param->value().c_str();
  }
  req.host = request->host().c_str();
  req.contentType = request->contentType().c_str();
  req.localAddress = request->client()->localIP().toString().c_str();
  req.chunked = request->hasHeader("Transfer-Encoding");

  if (request->hasHeader("Content-Length")) {
    String text = request->header("Content-Length");
    text.trim();
    bool digits = text.length() > 0 && text.length() <= 9;
    for (size_t i = 0; i < text.length(); i++) digits = digits && isDigit(text[i]);
    req.contentLength = digits ? text.toInt() : -1;
  }
  if (req.contentLength > 0 && req.contentLength <= wc::MAX_BODY && !req.chunked) {
    Body *body = (Body *)request->_tempObject;
    req.bodyComplete = body != nullptr && body->received == size_t(req.contentLength);
    if (req.bodyComplete) req.body.assign(body->bytes, body->received);
  }

  wc::Response res = api_.handle(req, millis());

  bool head = req.method == "HEAD";  // the headers of the answer, without its body
  AsyncWebServerResponse *response;
  if (res.asset != nullptr && !head) {
    response = request->beginResponse(res.status, res.asset->contentType, res.asset->data, res.asset->length);
    response->addHeader("Content-Encoding", "gzip");
  } else {
    response = request->beginResponse(res.status, res.contentType.c_str(), head ? "" : res.body.c_str());
  }
  if (!res.location.empty()) response->addHeader("Location", res.location.c_str());
  response->addHeader("Cache-Control", res.status == 302 ? "no-store" : "no-cache");
  request->send(response);
}
