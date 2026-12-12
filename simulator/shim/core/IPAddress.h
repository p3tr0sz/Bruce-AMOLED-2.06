#pragma once
#include <stdint.h>
#include "Printable.h"
#include "WString.h"
enum IPType { IPv4, IPv6 };
class IPAddress : public Printable {
public:
    IPAddress() : _a{0, 0, 0, 0} {}
    IPAddress(uint8_t a, uint8_t b, uint8_t c, uint8_t d) : _a{a, b, c, d} {}
    IPAddress(uint32_t v) { memcpy(_a, &v, 4); }
    IPAddress(const uint8_t *p) { memcpy(_a, p, 4); }
    IPAddress(const char *s) { fromString(s); }
    bool fromString(const char *s) {
        unsigned a, b, c, d;
        if (!s || sscanf(s, "%u.%u.%u.%u", &a, &b, &c, &d) != 4) return false;
        _a[0] = a; _a[1] = b; _a[2] = c; _a[3] = d;
        return true;
    }
    bool fromString(const String &s) { return fromString(s.c_str()); }
    operator uint32_t() const { uint32_t v; memcpy(&v, _a, 4); return v; }
    bool operator==(const IPAddress &o) const { return memcmp(_a, o._a, 4) == 0; }
    bool operator!=(const IPAddress &o) const { return !(*this == o); }
    uint8_t operator[](int i) const { return _a[i]; }
    uint8_t &operator[](int i) { return _a[i]; }
    String toString(bool includeZone = false) const {
        char b[20];
        snprintf(b, sizeof(b), "%u.%u.%u.%u", _a[0], _a[1], _a[2], _a[3]);
        return String(b);
    }
    size_t printTo(Print &p) const override;
    IPType type() const { return IPv4; }
private:
    uint8_t _a[4];
};
extern const IPAddress INADDR_NONE;
