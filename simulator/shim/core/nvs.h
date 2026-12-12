// Raw NVS API. Only the resistive-touch calibration uses it, which this board
// does not have: every open fails, as on a factory-fresh flash.
#pragma once
#include "esp_err.h"
#include <stdint.h>

typedef uint32_t nvs_handle_t;
typedef enum { NVS_READONLY, NVS_READWRITE } nvs_open_mode_t;

static inline esp_err_t nvs_open(const char *, nvs_open_mode_t, nvs_handle_t *) { return ESP_FAIL; }
static inline void nvs_close(nvs_handle_t) {}
static inline esp_err_t nvs_commit(nvs_handle_t) { return ESP_FAIL; }
static inline esp_err_t nvs_get_u8(nvs_handle_t, const char *, uint8_t *) { return ESP_FAIL; }
static inline esp_err_t nvs_get_u16(nvs_handle_t, const char *, uint16_t *) { return ESP_FAIL; }
static inline esp_err_t nvs_set_u8(nvs_handle_t, const char *, uint8_t) { return ESP_FAIL; }
static inline esp_err_t nvs_set_u16(nvs_handle_t, const char *, uint16_t) { return ESP_FAIL; }
