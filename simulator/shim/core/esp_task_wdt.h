#pragma once
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
static inline esp_err_t esp_task_wdt_reset(void) { return ESP_OK; }
static inline esp_err_t esp_task_wdt_add(TaskHandle_t h) { (void)h; return ESP_OK; }
static inline esp_err_t esp_task_wdt_delete(TaskHandle_t h) { (void)h; return ESP_OK; }
static inline esp_err_t esp_task_wdt_deinit(void) { return ESP_OK; }
