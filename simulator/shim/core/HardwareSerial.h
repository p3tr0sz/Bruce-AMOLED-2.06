// Serial ports. Serial writes to the host's stdout; the other UARTs are sinks.
#pragma once
#include "Stream.h"
#include <stdarg.h>

#define SERIAL_8N1 0x800001c
#define SERIAL_8N2 0x800003c
#define SERIAL_8E1 0x800001e
#define SERIAL_7E1 0x800001a

class HardwareSerial : public Stream {
public:
    explicit HardwareSerial(int uart) : _uart(uart) {}
    void begin(unsigned long baud = 115200, uint32_t config = SERIAL_8N1, int8_t rxPin = -1, int8_t txPin = -1,
               bool invert = false, unsigned long timeout_ms = 20000UL, uint8_t rxfifo_full_thrhd = 120) {}
    void end(bool fullyTerminate = true) {}
    void updateBaudRate(unsigned long baud) {}
    int available() override;
    int availableForWrite() override { return 1024; }
    int peek() override;
    int read() override;
    size_t read(uint8_t *buffer, size_t size);
    void flush() override;
    void flush(bool txOnly) { flush(); }
    size_t write(uint8_t c) override;
    size_t write(const uint8_t *buffer, size_t size) override;
    using Print::write;
    size_t setRxBufferSize(size_t n) { return n; }
    size_t setTxBufferSize(size_t n) { return n; }
    void setDebugOutput(bool) {}
    bool setPins(int8_t rx, int8_t tx, int8_t cts = -1, int8_t rts = -1) { return true; }
    void setTimeout(unsigned long t) { Stream::setTimeout(t); }
    void setRxInvert(bool) {}
    uint32_t baudRate() { return 115200; }
    operator bool() const { return true; }

private:
    int _uart;
};

extern HardwareSerial Serial;
extern HardwareSerial Serial0;
extern HardwareSerial Serial1;
extern HardwareSerial Serial2;
