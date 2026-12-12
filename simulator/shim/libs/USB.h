#pragma once
#include <Arduino.h>
#include "esp_event.h"
class ESPUSB {
public:
    bool begin() { return true; }
    template <typename... A> void onEvent(A...) {}
    template <typename... A> bool productName(A...) { return true; }
    template <typename... A> bool manufacturerName(A...) { return true; }
    template <typename... A> bool VID(A...) { return true; }
    template <typename... A> bool PID(A...) { return true; }
};
extern ESPUSB USB;
