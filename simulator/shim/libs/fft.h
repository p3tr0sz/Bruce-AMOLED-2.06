#pragma once
typedef enum { FFT_REAL, FFT_COMPLEX } fft_type_t;
typedef enum { FFT_FORWARD, FFT_BACKWARD } fft_direction_t;
typedef struct { int size; float *input; float *output; float *twiddle_factors; fft_type_t type; fft_direction_t direction; unsigned int flags; } fft_config_t;
