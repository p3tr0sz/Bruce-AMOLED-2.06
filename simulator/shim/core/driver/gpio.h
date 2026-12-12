#pragma once
#include <stdint.h>
#include "esp_err.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef int gpio_num_t;
#define GPIO_NUM_NC (-1)
#define GPIO_NUM_MAX 49
#define GPIO_PIN_COUNT 49
#define SIM_GPIO_(n) GPIO_NUM_##n = n
enum {
    SIM_GPIO_(0), SIM_GPIO_(1), SIM_GPIO_(2), SIM_GPIO_(3), SIM_GPIO_(4), SIM_GPIO_(5), SIM_GPIO_(6), SIM_GPIO_(7),
    SIM_GPIO_(8), SIM_GPIO_(9), SIM_GPIO_(10), SIM_GPIO_(11), SIM_GPIO_(12), SIM_GPIO_(13), SIM_GPIO_(14), SIM_GPIO_(15),
    SIM_GPIO_(16), SIM_GPIO_(17), SIM_GPIO_(18), SIM_GPIO_(19), SIM_GPIO_(20), SIM_GPIO_(21), SIM_GPIO_(22), SIM_GPIO_(23),
    SIM_GPIO_(24), SIM_GPIO_(25), SIM_GPIO_(26), SIM_GPIO_(27), SIM_GPIO_(28), SIM_GPIO_(29), SIM_GPIO_(30), SIM_GPIO_(31),
    SIM_GPIO_(32), SIM_GPIO_(33), SIM_GPIO_(34), SIM_GPIO_(35), SIM_GPIO_(36), SIM_GPIO_(37), SIM_GPIO_(38), SIM_GPIO_(39),
    SIM_GPIO_(40), SIM_GPIO_(41), SIM_GPIO_(42), SIM_GPIO_(43), SIM_GPIO_(44), SIM_GPIO_(45), SIM_GPIO_(46), SIM_GPIO_(47),
    SIM_GPIO_(48)
};
typedef enum { GPIO_MODE_DISABLE = 0, GPIO_MODE_INPUT = 1, GPIO_MODE_OUTPUT = 2, GPIO_MODE_INPUT_OUTPUT = 3 } gpio_mode_t;
typedef enum { GPIO_PULLUP_ONLY, GPIO_PULLDOWN_ONLY, GPIO_PULLUP_PULLDOWN, GPIO_FLOATING } gpio_pull_mode_t;
static inline esp_err_t gpio_hold_en(gpio_num_t pin) { (void)pin; return ESP_OK; }
static inline esp_err_t gpio_hold_dis(gpio_num_t pin) { (void)pin; return ESP_OK; }
static inline void gpio_deep_sleep_hold_en(void) {}
static inline void gpio_deep_sleep_hold_dis(void) {}
static inline esp_err_t gpio_reset_pin(gpio_num_t pin) { (void)pin; return ESP_OK; }
static inline esp_err_t gpio_set_direction(gpio_num_t pin, gpio_mode_t m) { (void)pin; (void)m; return ESP_OK; }
static inline esp_err_t gpio_set_pull_mode(gpio_num_t pin, gpio_pull_mode_t m) { (void)pin; (void)m; return ESP_OK; }
static inline esp_err_t gpio_pullup_en(gpio_num_t pin) { (void)pin; return ESP_OK; }
static inline esp_err_t gpio_pulldown_dis(gpio_num_t pin) { (void)pin; return ESP_OK; }
esp_err_t gpio_set_level(gpio_num_t pin, uint32_t level);
int gpio_get_level(gpio_num_t pin);
#ifdef __cplusplus
}
#endif
