// Subset of esp32-hal.h: types and helpers the firmware expects from the HAL.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_sleep.h"
#include "esp_heap_caps.h"
#include "esp32-hal-psram.h"
#include "driver/gpio.h"
#include "soc/soc_caps.h"
#ifdef __cplusplus
extern "C" {
#endif
#ifndef F_CPU
#define F_CPU 240000000L
#endif
#define ARDUINO_RUNNING_CORE 1
#define ARDUINO_EVENT_RUNNING_CORE 1
float temperatureRead(void);
uint32_t getCpuFrequencyMhz(void);
bool setCpuFrequencyMhz(uint32_t mhz);
bool btStop(void);
bool btStarted(void);

// LEDC (PWM) - accepted and ignored
bool ledcAttach(uint8_t pin, uint32_t freq, uint8_t resolution);
bool ledcAttachChannel(uint8_t pin, uint32_t freq, uint8_t resolution, uint8_t channel);
bool ledcDetach(uint8_t pin);
bool ledcWrite(uint8_t pin, uint32_t duty);
uint32_t ledcWriteTone(uint8_t pin, uint32_t freq);
uint32_t ledcSetup(uint8_t channel, uint32_t freq, uint8_t resolution);
void ledcAttachPin(uint8_t pin, uint8_t channel);

static inline void enableCore0WDT(void) {}
static inline void disableCore0WDT(void) {}
static inline void enableCore1WDT(void) {}
static inline void disableCore1WDT(void) {}
static inline void enableLoopWDT(void) {}
static inline void disableLoopWDT(void) {}
static inline void feedLoopWDT(void) {}
#ifdef __cplusplus
}
#endif
