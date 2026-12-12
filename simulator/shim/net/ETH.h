#pragma once
#include <Arduino.h>
typedef int eth_phy_type_t;
class ETHClass {
public:
    template <typename... A> bool begin(A...) { return false; }
    void end() {}
    bool linkUp() { return false; }
    IPAddress localIP() { return IPAddress(); }
    IPAddress gatewayIP() { return IPAddress(); }
    IPAddress subnetMask() { return IPAddress(); }
    String macAddress() { return String(); }
    uint8_t *macAddress(uint8_t *mac) { memset(mac, 0, 6); return mac; }
};
extern ETHClass ETH;
