#pragma once
#include <stdint.h>
#include "WString.h"
class EspClass {
public:
    void restart();
    uint32_t getHeapSize() { return 400 * 1024; }
    uint32_t getFreeHeap() { return 300 * 1024; }
    uint32_t getMinFreeHeap() { return 280 * 1024; }
    uint32_t getMaxAllocHeap() { return 200 * 1024; }
    uint32_t getPsramSize() { return 8 * 1024 * 1024; }
    uint32_t getFreePsram() { return 7 * 1024 * 1024; }
    uint32_t getMinFreePsram() { return 7 * 1024 * 1024; }
    uint32_t getMaxAllocPsram() { return 6 * 1024 * 1024; }
    uint8_t getChipRevision() { return 2; }
    const char *getChipModel() { return "ESP32-S3 (simulated)"; }
    uint8_t getChipCores() { return 2; }
    uint32_t getCpuFreqMHz() { return 240; }
    const char *getSdkVersion() { return "sim"; }
    const char *getCoreVersion() { return "3.3.9-sim"; }
    uint32_t getFlashChipSize() { return 16 * 1024 * 1024; }
    uint32_t getFlashChipSpeed() { return 80000000; }
    uint32_t getSketchSize() { return 4 * 1024 * 1024; }
    uint32_t getFreeSketchSpace() { return 2 * 1024 * 1024; }
    String getSketchMD5() { return String("00000000000000000000000000000000"); }
    uint64_t getEfuseMac() { return 0x0000DEC0DEB2UL; }
    void deepSleep(uint64_t us);
};
extern EspClass ESP;
