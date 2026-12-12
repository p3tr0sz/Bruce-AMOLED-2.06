#pragma once
#include <Arduino.h>
enum class DNSReplyCode { NoError = 0, FormError = 1, ServerFailure = 2, NonExistentDomain = 3, NotImplemented = 4, Refused = 5 };
class DNSServer {
public:
    bool start(uint16_t port = 53, const String &domain = "*", const IPAddress &ip = IPAddress()) { return true; }
    void stop() {}
    void processNextRequest() {}
    void setErrorReplyCode(DNSReplyCode) {}
    void setTTL(uint32_t) {}
};
