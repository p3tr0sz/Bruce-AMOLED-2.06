// FreeRTOS on the host: tasks are std::threads, see host/rtos.cpp.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef uint32_t TickType_t;
typedef int BaseType_t;
typedef unsigned int UBaseType_t;
typedef uint32_t StackType_t;
#define pdFALSE 0
#define pdTRUE 1
#define pdPASS 1
#define pdFAIL 0
#define portMAX_DELAY 0xffffffffUL
#define portTICK_PERIOD_MS 1
#define portTICK_RATE_MS 1
#define configTICK_RATE_HZ 1000
#define configMAX_PRIORITIES 25
#define tskIDLE_PRIORITY 0
#define pdMS_TO_TICKS(ms) ((TickType_t)(ms))
#define pdTICKS_TO_MS(t) ((uint32_t)(t))
#define tskNO_AFFINITY 0x7fffffff
typedef struct { int dummy; } portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED { 0 }
#define portENTER_CRITICAL(m) (void)(m)
#define portEXIT_CRITICAL(m) (void)(m)
#define portENTER_CRITICAL_ISR(m) (void)(m)
#define portEXIT_CRITICAL_ISR(m) (void)(m)
#define taskENTER_CRITICAL(m) (void)(m)
#define taskEXIT_CRITICAL(m) (void)(m)
#define portYIELD_FROM_ISR(...)
#define portYIELD()
#define xPortGetCoreID() 1
#define xPortInIsrContext() 0
size_t xPortGetFreeHeapSize(void);
#ifdef __cplusplus
}
#endif
