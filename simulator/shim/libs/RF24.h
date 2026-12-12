#pragma once
#include <Arduino.h>
#include <SPI.h>
typedef enum { RF24_PA_MIN = 0, RF24_PA_LOW, RF24_PA_HIGH, RF24_PA_MAX, RF24_PA_ERROR } rf24_pa_dbm_e;
typedef enum { RF24_1MBPS = 0, RF24_2MBPS, RF24_250KBPS } rf24_datarate_e;
typedef enum { RF24_CRC_DISABLED = 0, RF24_CRC_8, RF24_CRC_16 } rf24_crclength_e;
class RF24 {
public:
    template <typename... A> RF24(A...) {}
    template <typename... A> bool begin(A...) { return false; }
    template <typename... A> void setPALevel(A...) {}
    template <typename... A> bool setDataRate(A...) { return false; }
    template <typename... A> void setChannel(A...) {}
    template <typename... A> void setAutoAck(A...) {}
    template <typename... A> void setCRCLength(A...) {}
    template <typename... A> void setAddressWidth(A...) {}
    template <typename... A> void setPayloadSize(A...) {}
    template <typename... A> void setRetries(A...) {}
    template <typename... A> void openWritingPipe(A...) {}
    template <typename... A> void openReadingPipe(A...) {}
    template <typename... A> void startConstCarrier(A...) {}
    template <typename... A> bool write(A...) { return false; }
    template <typename... A> bool writeFast(A...) { return false; }
    template <typename... A> void read(A...) {}
    void stopConstCarrier() {}
    void startListening() {}
    void stopListening() {}
    void powerDown() {}
    void powerUp() {}
    void disableCRC() {}
    void disableDynamicPayloads() {}
    void flush_rx() {}
    void flush_tx() {}
    bool available() { return false; }
    bool testCarrier() { return false; }
    bool testRPD() { return false; }
    bool isChipConnected() { return false; }
};
