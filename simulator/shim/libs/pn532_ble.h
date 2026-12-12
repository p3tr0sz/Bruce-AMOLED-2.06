#pragma once
#include <Arduino.h>
#include <string>
class PN532_BLE {
public:
    template <typename... A> PN532_BLE(A...) {}
    std::string getName() { return ""; }
};
