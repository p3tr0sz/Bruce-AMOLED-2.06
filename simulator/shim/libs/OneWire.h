#pragma once
#include <Arduino.h>
class OneWire {
public:
    template <typename... A> OneWire(A...) {}
    template <typename... A> void begin(A...) {}
    uint8_t reset() { return 0; }
    void reset_search() {}
    bool search(uint8_t *) { return false; }
    void write(uint8_t, uint8_t power = 0) {}
    uint8_t read() { return 0xFF; }
    void write_bit(uint8_t) {}
    uint8_t read_bit() { return 1; }
    void skip() {}
    static uint8_t crc8(const uint8_t *, uint8_t) { return 0; }
};
