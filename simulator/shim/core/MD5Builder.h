// MD5Builder of arduino-esp32, with a self-contained MD5 (RFC 1321).
#pragma once
#include <Stream.h>
#include <WString.h>
class MD5Builder {
public:
    void begin();
    void add(const uint8_t *data, size_t len);
    void add(const char *data) { add((const uint8_t *)data, strlen(data)); }
    void add(const String &data) { add((const uint8_t *)data.c_str(), data.length()); }
    void addHexString(const char *data);
    void addHexString(const String &data) { addHexString(data.c_str()); }
    bool addStream(Stream &stream, const size_t maxLen);
    void calculate();
    void getBytes(uint8_t *output) const { memcpy(output, _digest, 16); }
    void getChars(char *output) const;
    String toString() const;
private:
    void transform(const uint8_t block[64]);
    uint32_t _state[4];
    uint64_t _bits;
    uint8_t _buf[64];
    size_t _bufLen;
    uint8_t _digest[16];
};
