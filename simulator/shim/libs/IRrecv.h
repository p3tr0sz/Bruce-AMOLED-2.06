#pragma once
#include "IRremoteESP8266.h"
class decode_results {
public:
    decode_type_t decode_type = UNKNOWN;
    uint64_t value = 0;
    uint32_t address = 0, command = 0;
    uint16_t bits = 0;
    volatile uint16_t *rawbuf = nullptr;
    uint16_t rawlen = 0;
    bool overflow = false, repeat = false;
    uint8_t state[kStateSizeMax] = {0};
};
class IRrecv {
public:
    explicit IRrecv(uint16_t pin, uint16_t bufsize = 100, uint8_t timeout = kTimeoutMs, bool save_buffer = false,
                    uint8_t timer_num = 0) {}
    template <typename... A> void enableIRIn(A...) {}
    void disableIRIn() {}
    void pause() {}
    void resume() {}
    template <typename... A> bool decode(A...) { return false; }
    template <typename... A> void setUnknownThreshold(A...) {}
    template <typename... A> void setTolerance(A...) {}
};
