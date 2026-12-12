// I2C master. Devices on the bus are models registered by the virtual board
// (host/board.cpp): the FT3168 touch controller answers at 0x38.
#pragma once
#include "Arduino.h"
class TwoWire : public Stream {
public:
    explicit TwoWire(uint8_t bus = 0) : _bus(bus) {}
    bool begin(int sda = -1, int scl = -1, uint32_t frequency = 0);
    bool begin(uint8_t addr, int sda, int scl, uint32_t frequency) { return true; }
    bool end();
    bool setPins(int sda, int scl) { _sda = sda; _scl = scl; return true; }
    bool setClock(uint32_t) { return true; }
    uint32_t getClock() { return 100000; }
    void setTimeOut(uint16_t) {}
    uint16_t getTimeOut() { return 50; }
    void setTimeout(uint16_t) {}
    void beginTransmission(uint8_t address);
    void beginTransmission(int address) { beginTransmission((uint8_t)address); }
    uint8_t endTransmission(bool sendStop = true);
    size_t requestFrom(uint8_t address, size_t size, bool sendStop = true);
    size_t requestFrom(int address, int size) { return requestFrom((uint8_t)address, (size_t)size, true); }
    size_t requestFrom(int address, int size, int sendStop) { return requestFrom((uint8_t)address, (size_t)size, sendStop != 0); }
    size_t requestFrom(uint8_t address, uint8_t size) { return requestFrom(address, (size_t)size, true); }
    size_t write(uint8_t) override;
    size_t write(const uint8_t *, size_t) override;
    using Print::write;
    int available() override;
    int read() override;
    int peek() override;
    void flush() override {}
    size_t readBytes(uint8_t *buffer, size_t len);
    int _sda = -1, _scl = -1;
private:
    uint8_t _bus;
    uint8_t _addr = 0;
    uint8_t _tx[256];
    size_t _txLen = 0;
    uint8_t _rx[256];
    size_t _rxLen = 0, _rxPos = 0;
    uint8_t _reg = 0;
    bool _started = false;
};
extern TwoWire Wire;
extern TwoWire Wire1;
