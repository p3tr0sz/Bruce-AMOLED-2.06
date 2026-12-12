#pragma once
#include <Arduino.h>
#include <SPI.h>
class ELECHOUSE_CC1101 {
public:
    template <typename... A> void setSpiPin(A...) {}
    template <typename... A> void setSPIinstance(A...) {}
    template <typename... A> void setGDO(A...) {}
    template <typename... A> void setGDO0(A...) {}
    template <typename... A> void setBeginEndLogic(A...) {}
    void Init() {}
    bool getCC1101() { return false; }
    template <typename... A> void setMHZ(A...) {}
    template <typename... A> void setModulation(A...) {}
    template <typename... A> void setRxBW(A...) {}
    template <typename... A> void setDeviation(A...) {}
    template <typename... A> void setPA(A...) {}
    template <typename... A> void setDRate(A...) {}
    template <typename... A> void setCCMode(A...) {}
    template <typename... A> void setPktFormat(A...) {}
    template <typename... A> void setSyncMode(A...) {}
    template <typename... A> void setDcFilterOff(A...) {}
    template <typename... A> void SpiWriteReg(A...) {}
    template <typename... A> uint8_t SpiReadReg(A...) { return 0; }
    template <typename... A> uint8_t SpiReadStatus(A...) { return 0; }
    template <typename... A> void SpiStrobe(A...) {}
    void SetRx() {}
    template <typename... A> void SetRx(A...) {}
    void SetTx() {}
    template <typename... A> void SetTx(A...) {}
    void setSidle() {}
    void goSleep() {}
    int getRssi() { return -100; }
    uint8_t getLqi() { return 0; }
    uint8_t getMode() { return 0; }
};
extern ELECHOUSE_CC1101 ELECHOUSE_cc1101;
