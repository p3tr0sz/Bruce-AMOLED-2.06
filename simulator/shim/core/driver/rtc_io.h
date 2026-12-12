#pragma once
#include "driver/gpio.h"
static inline esp_err_t rtc_gpio_pullup_en(gpio_num_t p) { (void)p; return ESP_OK; }
static inline esp_err_t rtc_gpio_pulldown_dis(gpio_num_t p) { (void)p; return ESP_OK; }
static inline esp_err_t rtc_gpio_hold_en(gpio_num_t p) { (void)p; return ESP_OK; }
