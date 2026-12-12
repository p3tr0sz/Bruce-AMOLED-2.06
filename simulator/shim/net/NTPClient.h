// NTP client that answers with the host clock.
#pragma once
#include <Arduino.h>
#include <Udp.h>
class NTPClient {
public:
    NTPClient(UDP &) {}
    NTPClient(UDP &, long timeOffset) : _offset(timeOffset) {}
    NTPClient(UDP &, const char *, long timeOffset = 0, unsigned long updateInterval = 60000) : _offset(timeOffset) {}
    void begin() {}
    void begin(unsigned int) {}
    bool update() { return true; }
    bool forceUpdate() { return true; }
    bool isTimeSet() const { return true; }
    void setTimeOffset(int offset) { _offset = offset; }
    void setUpdateInterval(unsigned long) {}
    void setPoolServerName(const char *) {}
    unsigned long getEpochTime() const { return (unsigned long)(time(nullptr) + _offset); }
    int getDay() const { return (int)(((getEpochTime() / 86400L) + 4) % 7); }
    int getHours() const { return (int)((getEpochTime() % 86400L) / 3600); }
    int getMinutes() const { return (int)((getEpochTime() % 3600) / 60); }
    int getSeconds() const { return (int)(getEpochTime() % 60); }
    String getFormattedTime() const {
        char b[16];
        snprintf(b, sizeof(b), "%02d:%02d:%02d", getHours(), getMinutes(), getSeconds());
        return String(b);
    }
    void end() {}
private:
    long _offset = 0;
};
