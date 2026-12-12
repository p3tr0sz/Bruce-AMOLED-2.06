#pragma once
#include "IRremoteESP8266.h"
class IRsend {
public:
    explicit IRsend(uint16_t pin, bool inverted = false, bool use_modulation = true) {}
    void begin() {}
    template <typename... A> void sendRaw(A...) {}
    template <typename... A> bool send(A...) { return false; }
    template <typename... A> void sendNEC(A...) {}
    template <typename... A> void sendSony(A...) {}
    template <typename... A> void sendSAMSUNG(A...) {}
    template <typename... A> void sendRC5(A...) {}
    template <typename... A> void sendRC6(A...) {}
    template <typename... A> void sendPanasonic64(A...) {}
    template <typename... A> void sendPronto(A...) {}
    template <typename... A> void enableIROut(A...) {}
    template <typename... A> uint16_t mark(A...) { return 0; }
    template <typename... A> void space(A...) {}
    template <typename... A> uint32_t encodeNEC(A...) { return 0; }
    template <typename... A> void sendGeneric(A...) {}
};
