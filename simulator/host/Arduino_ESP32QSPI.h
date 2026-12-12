// Drop-in for Arduino_GFX's Arduino_ESP32QSPI data bus: same constructor, but
// every command/data byte goes to the simulated CO5300 instead of the SPI
// peripheral. The Arduino_CO5300 driver on top of it is the real one.
#pragma once
#include "Arduino_DataBus.h"

class Arduino_ESP32QSPI : public Arduino_DataBus {
public:
    Arduino_ESP32QSPI(int8_t cs, int8_t sck, int8_t mosi, int8_t miso, int8_t quadwp, int8_t quadhd,
                      bool is_shared_interface = false);

    bool begin(int32_t speed = GFX_NOT_DEFINED, int8_t dataMode = GFX_NOT_DEFINED) override;
    void beginWrite() override;
    void endWrite() override;
    void writeCommand(uint8_t) override;
    void writeCommand16(uint16_t) override;
    void writeCommandBytes(uint8_t *data, uint32_t len) override;
    void write(uint8_t) override;
    void write16(uint16_t) override;
    void writeC8D8(uint8_t c, uint8_t d) override;
    void writeC8D16(uint8_t c, uint16_t d) override;
    void writeC8D16D16(uint8_t c, uint16_t d1, uint16_t d2) override;
    void writeRepeat(uint16_t p, uint32_t len) override;
    void writeBytes(uint8_t *data, uint32_t len) override;
    void writePixels(uint16_t *data, uint32_t len) override;
};
