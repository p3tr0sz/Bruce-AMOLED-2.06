#pragma once
#include <Arduino.h>
struct CRGB {
    uint8_t r = 0, g = 0, b = 0;
    CRGB() {}
    CRGB(uint8_t r_, uint8_t g_, uint8_t b_) : r(r_), g(g_), b(b_) {}
    CRGB(uint32_t c) : r((c >> 16) & 0xFF), g((c >> 8) & 0xFF), b(c & 0xFF) {}
    enum HTMLColorCode : uint32_t { Black = 0, Red = 0xFF0000, Green = 0x008000, Blue = 0x0000FF, White = 0xFFFFFF, Purple = 0x800080, Orange = 0xFFA500, Yellow = 0xFFFF00, Cyan = 0x00FFFF };
};
struct CHSV {
    uint8_t h = 0, s = 0, v = 0;
    CHSV() {}
    CHSV(uint8_t h_, uint8_t s_, uint8_t v_) : h(h_), s(s_), v(v_) {}
};
class CFastLED {
public:
    void show() {}
    void clear(bool writeData = false) {}
    void setBrightness(uint8_t) {}
    template <typename... A> void showColor(A...) {}
};
extern CFastLED FastLED;
