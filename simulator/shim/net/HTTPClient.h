#pragma once
#include <Arduino.h>
#include "WiFiClient.h"
#define HTTP_CODE_OK 200
#define HTTPC_STRICT_FOLLOW_REDIRECTS 1
#define HTTPC_FORCE_FOLLOW_REDIRECTS 2
class HTTPClient {
public:
    bool begin(const String &) { return false; }
    bool begin(WiFiClient &, const String &) { return false; }
    void end() {}
    void addHeader(const String &, const String &, bool first = false, bool replace = true) {}
    void setTimeout(uint16_t) {}
    void setConnectTimeout(int32_t) {}
    void setFollowRedirects(int) {}
    void setUserAgent(const String &) {}
    void setReuse(bool) {}
    void collectHeaders(const char *[], size_t) {}
    String header(const char *) { return String(); }
    int GET() { return -1; }
    int POST(const String &) { return -1; }
    int POST(uint8_t *, size_t) { return -1; }
    int PUT(const String &) { return -1; }
    int sendRequest(const char *, const String &payload = String()) { return -1; }
    int sendRequest(const char *, Stream *, size_t) { return -1; }
    int getSize() { return 0; }
    String getString() { return String(); }
    WiFiClient &getStream() { return _c; }
    WiFiClient *getStreamPtr() { return &_c; }
    int writeToStream(Stream *) { return 0; }
    bool connected() { return false; }
    String errorToString(int) { return String("no network in simulator"); }
private:
    WiFiClient _c;
};
