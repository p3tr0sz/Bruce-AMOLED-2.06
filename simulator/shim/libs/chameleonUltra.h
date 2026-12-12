#pragma once
#include <Arduino.h>
class ChameleonUltra {
public:
    template <typename... A> ChameleonUltra(A...) {}
    struct LfTag { uint8_t uidByte[5] = {0}; uint8_t size = 0; };
    struct HfTag { uint8_t uidByte[10] = {0}; uint8_t size = 0; uint8_t sak = 0; uint8_t atqaByte[2] = {0}; };
    struct DeviceSettings {};
    enum { HW_MODE_EMULATOR = 0, HW_MODE_READER = 1 };
    typedef uint8_t TagType;
    typedef uint8_t RspStatus;
};
