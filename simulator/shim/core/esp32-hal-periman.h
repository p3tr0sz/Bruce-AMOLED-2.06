// Peripheral manager: which bus owns a pin. Pins are never reported as I2C, so
// the firmware's stuck-bus watchdog leaves the simulated bus alone.
#pragma once
#include <stdint.h>

typedef enum {
    ESP32_BUS_TYPE_INIT,
    ESP32_BUS_TYPE_GPIO,
    ESP32_BUS_TYPE_I2C_MASTER_SDA,
    ESP32_BUS_TYPE_I2C_MASTER_SCL,
} peripheral_bus_type_t;

static inline peripheral_bus_type_t perimanGetPinBusType(uint8_t) { return ESP32_BUS_TYPE_INIT; }
