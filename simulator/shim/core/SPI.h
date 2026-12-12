// SPI bus object. Nothing is wired to it in the simulator (the panel sits on
// the QSPI bus, the SD card is a host directory), so transfers return 0xFF.
#pragma once
#include "Arduino.h"
#define SPI_MODE0 0
#define SPI_MODE1 1
#define SPI_MODE2 2
#define SPI_MODE3 3
#define FSPI 0
#define HSPI 1
#define VSPI FSPI
#define SPI2_HOST 1
#define SPI3_HOST 2
#define SPI_HAS_TRANSACTION 1
#ifndef SS
#define SS -1
#endif
class SPISettings {
public:
    SPISettings() {}
    SPISettings(uint32_t clock, uint8_t bitOrder, uint8_t dataMode) {}
};
class SPIClass {
public:
    SPIClass(uint8_t bus = HSPI) : _bus(bus) {}
    bool begin(int8_t sck = -1, int8_t miso = -1, int8_t mosi = -1, int8_t ss = -1) {
        _sck = sck; _miso = miso; _mosi = mosi; _ss = ss;
        return true;
    }
    void end() {}
    void setHwCs(bool) {}
    void setBitOrder(uint8_t) {}
    void setDataMode(uint8_t) {}
    void setFrequency(uint32_t) {}
    void setClockDivider(uint32_t) {}
    void beginTransaction(SPISettings) {}
    void endTransaction() {}
    uint8_t transfer(uint8_t) { return 0xFF; }
    uint16_t transfer16(uint16_t) { return 0xFFFF; }
    uint32_t transfer32(uint32_t) { return 0xFFFFFFFF; }
    void transfer(void *data, uint32_t size) { memset(data, 0xFF, size); }
    void transferBytes(const uint8_t *data, uint8_t *out, uint32_t size) { if (out) memset(out, 0xFF, size); }
    void write(uint8_t) {}
    void write16(uint16_t) {}
    void write32(uint32_t) {}
    void writeBytes(const uint8_t *, uint32_t) {}
    void writePixels(const void *, uint32_t) {}
    void writePattern(const uint8_t *, uint8_t, uint32_t) {}
    int8_t pinSS() { return _ss; }
    void *bus() { return this; }
    int8_t _sck = -1, _miso = -1, _mosi = -1, _ss = -1;
private:
    uint8_t _bus;
};
extern SPIClass SPI;
