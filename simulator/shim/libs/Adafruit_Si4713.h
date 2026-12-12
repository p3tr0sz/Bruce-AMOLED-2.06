#pragma once
#include <Arduino.h>
#include <Wire.h>
class Adafruit_Si4713 {
public:
    template <typename... A> Adafruit_Si4713(A...) {}
    template <typename... A> bool begin(A...) { return false; }
    template <typename... A> void setTXpower(A...) {}
    template <typename... A> void tuneFM(A...) {}
    template <typename... A> void readTuneStatus(A...) {}
    template <typename... A> void readTuneMeasure(A...) {}
    template <typename... A> void beginRDS(A...) {}
    template <typename... A> void setRDSstation(A...) {}
    template <typename... A> void setRDSbuffer(A...) {}
    template <typename... A> void setGPIOctrl(A...) {}
    template <typename... A> void setGPIO(A...) {}
    template <typename... A> void reset(A...) {}
    uint16_t currFreq = 0;
    uint8_t currdBuV = 0, currAntCap = 0, currNoiseLevel = 0;
};
