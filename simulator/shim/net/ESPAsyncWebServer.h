// Types of ESPAsyncWebServer that appear in firmware headers. The WebUI
// itself is not part of the simulator.
#pragma once
#include <Arduino.h>
#include <FS.h>
#include <functional>
#include "AsyncTCP.h"
typedef enum { HTTP_GET = 1, HTTP_POST = 2, HTTP_DELETE = 4, HTTP_PUT = 8, HTTP_PATCH = 16, HTTP_HEAD = 32, HTTP_OPTIONS = 64, HTTP_ANY = 127 } WebRequestMethod;
class AsyncWebServerResponse {
public:
    void addHeader(const char *, const char *) {}
    void addHeader(const String &, const String &) {}
};
class AsyncWebParameter {
public:
    const String &name() const { return _s; }
    const String &value() const { return _s; }
private:
    String _s;
};
class AsyncWebServerRequest {
public:
    void send(int, const char *type = "", const String &content = String()) {}
    void send(AsyncWebServerResponse *) {}
    void send(fs::FS &, const String &, const String &type = String(), bool download = false) {}
    void redirect(const String &) {}
    bool hasArg(const char *) const { return false; }
    String arg(const char *) const { return String(); }
    bool hasParam(const String &, bool post = false, bool file = false) const { return false; }
    const AsyncWebParameter *getParam(const String &, bool post = false, bool file = false) const { return nullptr; }
    bool hasHeader(const String &) const { return false; }
    String header(const char *) const { return String(); }
    const String &url() const { return _s; }
    String host() const { return String(); }
    int method() const { return HTTP_GET; }
    AsyncWebServerResponse *beginResponse(int, const String &type = String(), const String &content = String()) { return &_r; }
    AsyncWebServerResponse *beginResponse(fs::FS &, const String &, const String &type = String(), bool download = false) { return &_r; }
    void *_tempObject = nullptr;
    fs::File _tempFile;
private:
    String _s;
    AsyncWebServerResponse _r;
};
typedef std::function<void(AsyncWebServerRequest *)> ArRequestHandlerFunction;
class AsyncWebHandler {};
class AsyncWebServer {
public:
    AsyncWebServer(uint16_t port) {}
    void begin() {}
    void end() {}
    void reset() {}
    template <typename... A> AsyncWebHandler &on(A...) { return _h; }
    template <typename F> void onNotFound(F) {}
    template <typename F> void onFileUpload(F) {}
private:
    AsyncWebHandler _h;
};
