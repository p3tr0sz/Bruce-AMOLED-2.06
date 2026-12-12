// AXP2101 PMU as seen through XPowersLib, backed by the simulated battery and
// power key (host/sim.h).
#pragma once
#include <Wire.h>
#include "../../host/sim.h"

#define AXP2101_SLAVE_ADDRESS 0x34
#define XPOWERS_AXP2101_ALL_IRQ 0xFFFFFFFFull
#define XPOWERS_AXP2101_PKEY_POSITIVE_IRQ (1ull << 8) // released
#define XPOWERS_AXP2101_PKEY_NEGATIVE_IRQ (1ull << 9) // pressed

class XPowersAXP2101 {
public:
    bool init(TwoWire &, int, int, uint8_t) { return true; }
    bool begin(TwoWire &w, uint8_t addr, int sda, int scl) { return init(w, sda, scl, addr); }
    void enableBattDetection() {}
    void enableSystemVoltageMeasure() {}
    void enableBattVoltageMeasure() {}
    void enableVbusVoltageMeasure() {}
    void enableGauge() {}
    void enableCellbatteryCharge() {}
    void enableIRQ(uint64_t) {}
    void disableIRQ(uint64_t) {}
    void clearIrqStatus() { _pressed = _released = false; }
    uint64_t getIrqStatus() {
        // The chip latches the edges of the key; here they come from its state
        const bool down = sim::pmu.pkeyDown;
        if (down && !_wasDown) _pressed = true;
        if (!down && _wasDown) _released = true;
        _wasDown = down;
        return (_pressed ? XPOWERS_AXP2101_PKEY_NEGATIVE_IRQ : 0) |
               (_released ? XPOWERS_AXP2101_PKEY_POSITIVE_IRQ : 0);
    }
    bool isPekeyNegativeIrq() { return _pressed; }
    bool isPekeyPositiveIrq() { return _released; }
    int getBatteryPercent() { return sim::pmu.batteryPresent ? sim::pmu.percent.load() : -1; }
    bool isBatteryConnect() { return sim::pmu.batteryPresent; }
    bool isCharging() { return sim::pmu.charging; }
    bool isVbusIn() { return sim::pmu.charging; }
    uint16_t getBattVoltage() { return 3300 + sim::pmu.percent * 9; }
    uint16_t getVbusVoltage() { return sim::pmu.charging ? 5000 : 0; }
    uint16_t getSystemVoltage() { return 4000; }
    void shutdown() { sim::pmu.shutdown = true; }

private:
    bool _pressed = false, _released = false, _wasDown = false;
};
