#include "Arduino_ESP32QSPI.h"
#include "panel.h"

using sim::panel;

Arduino_ESP32QSPI::Arduino_ESP32QSPI(int8_t, int8_t, int8_t, int8_t, int8_t, int8_t, bool) {}

bool Arduino_ESP32QSPI::begin(int32_t, int8_t) { return true; }
void Arduino_ESP32QSPI::beginWrite() {}
void Arduino_ESP32QSPI::endWrite() {}

void Arduino_ESP32QSPI::writeCommand(uint8_t c) { panel().command(c); }
void Arduino_ESP32QSPI::writeCommand16(uint16_t c) { panel().command((uint8_t)c); }
void Arduino_ESP32QSPI::writeCommandBytes(uint8_t *data, uint32_t len) {
    for (uint32_t i = 0; i < len; i++) panel().command(data[i]);
}
void Arduino_ESP32QSPI::write(uint8_t d) { panel().data(&d, 1); }
void Arduino_ESP32QSPI::write16(uint16_t d) {
    uint8_t b[2] = {(uint8_t)(d >> 8), (uint8_t)d};
    panel().data(b, 2);
}
void Arduino_ESP32QSPI::writeC8D8(uint8_t c, uint8_t d) {
    panel().command(c);
    panel().data(&d, 1);
}
void Arduino_ESP32QSPI::writeC8D16(uint8_t c, uint16_t d) {
    panel().command(c);
    write16(d);
}
void Arduino_ESP32QSPI::writeC8D16D16(uint8_t c, uint16_t d1, uint16_t d2) {
    panel().command(c);
    write16(d1);
    write16(d2);
}
void Arduino_ESP32QSPI::writeRepeat(uint16_t p, uint32_t len) { panel().pixelRepeat(p, len); }
void Arduino_ESP32QSPI::writeBytes(uint8_t *data, uint32_t len) { panel().data(data, len); }
void Arduino_ESP32QSPI::writePixels(uint16_t *data, uint32_t len) { panel().pixels(data, len); }
