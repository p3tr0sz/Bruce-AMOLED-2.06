// log_x() macros of arduino-esp32, routed to stderr.
#pragma once
#include <stdio.h>
#ifndef CORE_DEBUG_LEVEL
#define CORE_DEBUG_LEVEL 1
#endif
#define ARDUHAL_LOG_LEVEL_NONE 0
#define ARDUHAL_LOG_LEVEL_ERROR 1
#define ARDUHAL_LOG_LEVEL_WARN 2
#define ARDUHAL_LOG_LEVEL_INFO 3
#define ARDUHAL_LOG_LEVEL_DEBUG 4
#define ARDUHAL_LOG_LEVEL_VERBOSE 5
#define ARDUHAL_LOG_LEVEL CORE_DEBUG_LEVEL
#define SIM_LOG_(lvl, tag, fmt, ...)                                                                         \
    do {                                                                                                     \
        if (CORE_DEBUG_LEVEL >= lvl) fprintf(stderr, "[" tag "] " fmt "\n", ##__VA_ARGS__);                  \
    } while (0)
#define log_e(fmt, ...) SIM_LOG_(1, "E", fmt, ##__VA_ARGS__)
#define log_w(fmt, ...) SIM_LOG_(2, "W", fmt, ##__VA_ARGS__)
#define log_i(fmt, ...) SIM_LOG_(3, "I", fmt, ##__VA_ARGS__)
#define log_d(fmt, ...) SIM_LOG_(4, "D", fmt, ##__VA_ARGS__)
#define log_v(fmt, ...) SIM_LOG_(5, "V", fmt, ##__VA_ARGS__)
#define log_n(fmt, ...) SIM_LOG_(0, "N", fmt, ##__VA_ARGS__)
#define isr_log_e log_e
#define isr_log_w log_w
#define isr_log_i log_i
#define isr_log_d log_d
#define isr_log_v log_v
#define ESP_LOGE(tag, fmt, ...) SIM_LOG_(1, "E", fmt, ##__VA_ARGS__)
#define ESP_LOGW(tag, fmt, ...) SIM_LOG_(2, "W", fmt, ##__VA_ARGS__)
#define ESP_LOGI(tag, fmt, ...) SIM_LOG_(3, "I", fmt, ##__VA_ARGS__)
#define ESP_LOGD(tag, fmt, ...) SIM_LOG_(4, "D", fmt, ##__VA_ARGS__)
#define ESP_LOGV(tag, fmt, ...) SIM_LOG_(5, "V", fmt, ##__VA_ARGS__)
