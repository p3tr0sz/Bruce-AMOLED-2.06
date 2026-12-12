#pragma once
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
typedef union {
    struct {
        uint32_t duration0 : 15;
        uint32_t level0 : 1;
        uint32_t duration1 : 15;
        uint32_t level1 : 1;
    };
    uint32_t val;
} rmt_symbol_word_t;
typedef struct rmt_channel_t *rmt_channel_handle_t;
typedef struct rmt_encoder_t *rmt_encoder_handle_t;
typedef struct { size_t num_symbols; rmt_symbol_word_t *received_symbols; } rmt_rx_done_event_data_t;
typedef struct { uint32_t signal_range_min_ns, signal_range_max_ns; } rmt_receive_config_t;
