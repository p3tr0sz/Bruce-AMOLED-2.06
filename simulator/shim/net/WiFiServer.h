#pragma once
#include "WiFiClient.h"
class WiFiServer : public Server {
public:
    WiFiServer(uint16_t port = 80, uint8_t max_clients = 4) {}
    WiFiClient available() { return WiFiClient(); }
    WiFiClient accept() { return WiFiClient(); }
    void begin(uint16_t port = 0) override {}
    void end() {}
    void close() {}
    void stop() {}
    void setNoDelay(bool) {}
    bool hasClient() { return false; }
    size_t write(uint8_t) override { return 0; }
    size_t write(const uint8_t *, size_t) override { return 0; }
    using Print::write;
    operator bool() { return false; }
};
typedef WiFiServer NetworkServer;
