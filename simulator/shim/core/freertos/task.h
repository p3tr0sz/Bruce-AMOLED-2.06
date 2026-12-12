#pragma once
#include "freertos/FreeRTOS.h"
#ifdef __cplusplus
extern "C" {
#endif
struct SimTask;
typedef struct SimTask *TaskHandle_t;
typedef void (*TaskFunction_t)(void *);
typedef enum { eRunning = 0, eReady, eBlocked, eSuspended, eDeleted, eInvalid } eTaskState;

BaseType_t xTaskCreate(TaskFunction_t fn, const char *name, uint32_t stack, void *arg, UBaseType_t prio,
                       TaskHandle_t *handle);
BaseType_t xTaskCreatePinnedToCore(TaskFunction_t fn, const char *name, uint32_t stack, void *arg,
                                   UBaseType_t prio, TaskHandle_t *handle, BaseType_t core);
void vTaskDelete(TaskHandle_t handle);
void vTaskDelay(TickType_t ticks);
void vTaskDelayUntil(TickType_t *prev, TickType_t inc);
void vTaskSuspend(TaskHandle_t handle);
void vTaskResume(TaskHandle_t handle);
void vTaskPrioritySet(TaskHandle_t handle, UBaseType_t prio);
TaskHandle_t xTaskGetCurrentTaskHandle(void);
TickType_t xTaskGetTickCount(void);
UBaseType_t uxTaskGetStackHighWaterMark(TaskHandle_t handle);
UBaseType_t uxTaskPriorityGet(TaskHandle_t handle);
eTaskState eTaskGetState(TaskHandle_t handle);
const char *pcTaskGetName(TaskHandle_t handle);
BaseType_t xTaskNotifyGive(TaskHandle_t handle);
uint32_t ulTaskNotifyTake(BaseType_t clear, TickType_t ticks);
#define taskYIELD() vTaskDelay(0)
#define xTaskGetTickCountFromISR xTaskGetTickCount
#ifdef __cplusplus
}
#endif
