// FreeRTOS primitives on top of std::thread.
//
// Tasks are preemptive host threads. Suspension is cooperative: a suspended
// task parks itself at its next vTaskDelay()/delay(), which is enough for the
// way Bruce uses it (check() pauses the input task while it clears flags).
#include "sim.h"
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct SimTask {
    std::string name;
    std::mutex m;
    std::condition_variable cv;
    bool suspended = false;
    bool parked = false;
    bool deleted = false;
    uint32_t notify = 0;
};

namespace {
struct TaskExit {};
thread_local SimTask *tlsTask = nullptr;

SimTask *self() {
    if (!tlsTask) { // a thread not created through xTaskCreate (loopTask, SDL)
        tlsTask = new SimTask();
        tlsTask->name = "thread";
    }
    return tlsTask;
}

// Cancellation / suspension point of the calling task.
void checkpoint() {
    if (sim::exiting) {
        for (;;) std::this_thread::sleep_for(std::chrono::hours(1));
    }
    SimTask *t = self();
    std::unique_lock<std::mutex> lk(t->m);
    if (t->deleted) throw TaskExit();
    while (t->suspended) {
        t->parked = true;
        t->cv.notify_all();
        t->cv.wait(lk);
        if (t->deleted) throw TaskExit();
    }
    t->parked = false;
}
} // namespace

extern "C" {

BaseType_t xTaskCreatePinnedToCore(TaskFunction_t fn, const char *name, uint32_t, void *arg, UBaseType_t,
                                   TaskHandle_t *handle, BaseType_t) {
    SimTask *t = new SimTask(); // never freed: handles outlive tasks in the firmware
    t->name = name ? name : "task";
    if (handle) *handle = t;
    std::thread([t, fn, arg]() {
        tlsTask = t;
        try {
            fn(arg);
        } catch (TaskExit &) {
        } catch (sim::Unavailable &u) {
            fprintf(stderr, "[sim] task '%s' ended: %s is not available in the simulator\n", t->name.c_str(),
                    u.what);
        }
        std::lock_guard<std::mutex> lk(t->m);
        t->deleted = true;
        t->parked = true;
        t->cv.notify_all();
    }).detach();
    return pdPASS;
}

BaseType_t xTaskCreate(TaskFunction_t fn, const char *name, uint32_t stack, void *arg, UBaseType_t prio,
                       TaskHandle_t *handle) {
    return xTaskCreatePinnedToCore(fn, name, stack, arg, prio, handle, 0);
}

void vTaskDelete(TaskHandle_t handle) {
    if (handle == nullptr || handle == tlsTask) throw TaskExit();
    std::lock_guard<std::mutex> lk(handle->m);
    handle->deleted = true; // dies at its next delay
    handle->cv.notify_all();
}

void vTaskDelay(TickType_t ticks) {
    checkpoint();
    if (ticks == 0) std::this_thread::yield();
    else {
        // A cancellation point: vTaskDelete / vTaskSuspend wake the sleeper at once, as on hardware
        SimTask *t = self();
        std::unique_lock<std::mutex> lk(t->m);
        t->cv.wait_for(lk, std::chrono::milliseconds(ticks), [&] { return t->deleted || t->suspended; });
    }
    checkpoint();
}

void vTaskDelayUntil(TickType_t *prev, TickType_t inc) {
    TickType_t now = xTaskGetTickCount();
    TickType_t target = *prev + inc;
    if (target > now) vTaskDelay(target - now);
    *prev = target;
}

void vTaskSuspend(TaskHandle_t handle) {
    if (handle == nullptr || handle == tlsTask) {
        SimTask *t = self();
        {
            std::lock_guard<std::mutex> lk(t->m);
            t->suspended = true;
        }
        checkpoint();
        return;
    }
    std::unique_lock<std::mutex> lk(handle->m);
    handle->suspended = true;
    // Wait until the task is really parked so the caller can touch shared
    // state. Bounded: a task blocked elsewhere must not hang the UI.
    if (!handle->cv.wait_for(lk, std::chrono::milliseconds(100), [&] { return handle->parked || handle->deleted; }))
        fprintf(stderr, "[sim] vTaskSuspend: task '%s' did not park within 100 ms (blocked elsewhere)\n",
                handle->name.c_str());
}

void vTaskResume(TaskHandle_t handle) {
    if (!handle) return;
    std::lock_guard<std::mutex> lk(handle->m);
    handle->suspended = false;
    handle->cv.notify_all();
}

void vTaskPrioritySet(TaskHandle_t, UBaseType_t) {}
TaskHandle_t xTaskGetCurrentTaskHandle(void) { return self(); }
TickType_t xTaskGetTickCount(void) { return (TickType_t)(sim::nowMicros() / 1000); }
UBaseType_t uxTaskGetStackHighWaterMark(TaskHandle_t) { return 4096; }
UBaseType_t uxTaskPriorityGet(TaskHandle_t) { return 1; }
const char *pcTaskGetName(TaskHandle_t h) { return (h ? h : self())->name.c_str(); }
size_t xPortGetFreeHeapSize(void) { return 300 * 1024; }

eTaskState eTaskGetState(TaskHandle_t h) {
    if (!h) return eRunning;
    std::lock_guard<std::mutex> lk(h->m);
    if (h->deleted) return eDeleted;
    return h->suspended ? eSuspended : eReady;
}

BaseType_t xTaskNotifyGive(TaskHandle_t h) {
    if (!h) return pdFAIL;
    std::lock_guard<std::mutex> lk(h->m);
    h->notify++;
    h->cv.notify_all();
    return pdPASS;
}

uint32_t ulTaskNotifyTake(BaseType_t clear, TickType_t ticks) {
    SimTask *t = self();
    std::unique_lock<std::mutex> lk(t->m);
    auto ready = [&] { return t->notify > 0 || t->deleted; };
    if (ticks == portMAX_DELAY) t->cv.wait(lk, ready);
    else t->cv.wait_for(lk, std::chrono::milliseconds(ticks), ready);
    if (t->deleted) {
        lk.unlock();
        throw TaskExit(); // a deleted task must not keep spinning on its notification wait
    }
    uint32_t v = t->notify;
    if (v) t->notify = clear ? 0 : v - 1;
    return v;
}

} // extern "C"

// ---- semaphores -----------------------------------------------------------
struct SimSemaphore {
    bool recursive = false;
    std::recursive_timed_mutex rm;
    std::mutex m;
    std::condition_variable cv;
    unsigned count = 0, max = 1;
};

extern "C" {

SemaphoreHandle_t xSemaphoreCreateCounting(UBaseType_t max, UBaseType_t initial) {
    auto *s = new SimSemaphore();
    s->max = max;
    s->count = initial;
    return s;
}
SemaphoreHandle_t xSemaphoreCreateMutex(void) { return xSemaphoreCreateCounting(1, 1); }
SemaphoreHandle_t xSemaphoreCreateBinary(void) { return xSemaphoreCreateCounting(1, 0); }
SemaphoreHandle_t xSemaphoreCreateRecursiveMutex(void) {
    auto *s = new SimSemaphore();
    s->recursive = true;
    return s;
}

SemaphoreHandle_t xSemaphoreCreateRecursiveMutexStatic(StaticSemaphore_t *) { return xSemaphoreCreateRecursiveMutex(); }
SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *) { return xSemaphoreCreateMutex(); }

BaseType_t xSemaphoreTakeRecursive(SemaphoreHandle_t s, TickType_t ticks) {
    if (!s) return pdFALSE;
    if (ticks == portMAX_DELAY) {
        s->rm.lock();
        return pdTRUE;
    }
    return s->rm.try_lock_for(std::chrono::milliseconds(ticks)) ? pdTRUE : pdFALSE;
}
BaseType_t xSemaphoreGiveRecursive(SemaphoreHandle_t s) {
    if (!s) return pdFALSE;
    s->rm.unlock();
    return pdTRUE;
}

BaseType_t xSemaphoreTake(SemaphoreHandle_t s, TickType_t ticks) {
    if (!s) return pdFALSE;
    if (s->recursive) return xSemaphoreTakeRecursive(s, ticks);
    std::unique_lock<std::mutex> lk(s->m);
    auto ready = [&] { return s->count > 0; };
    if (ticks == portMAX_DELAY) s->cv.wait(lk, ready);
    else if (!s->cv.wait_for(lk, std::chrono::milliseconds(ticks), ready)) return pdFALSE;
    s->count--;
    return pdTRUE;
}
BaseType_t xSemaphoreGive(SemaphoreHandle_t s) {
    if (!s) return pdFALSE;
    if (s->recursive) return xSemaphoreGiveRecursive(s);
    std::lock_guard<std::mutex> lk(s->m);
    if (s->count >= s->max) return pdFALSE;
    s->count++;
    s->cv.notify_one();
    return pdTRUE;
}
BaseType_t xSemaphoreGiveFromISR(SemaphoreHandle_t s, BaseType_t *woken) {
    if (woken) *woken = pdFALSE;
    return xSemaphoreGive(s);
}
void vSemaphoreDelete(SemaphoreHandle_t) {} // leaked on purpose: may still be held

} // extern "C"

// ---- queues ---------------------------------------------------------------
struct SimQueue {
    std::mutex m;
    std::condition_variable cv;
    std::deque<std::vector<uint8_t>> items;
    size_t length = 0, itemSize = 0;
};

extern "C" {

QueueHandle_t xQueueCreate(UBaseType_t length, UBaseType_t itemSize) {
    auto *q = new SimQueue();
    q->length = length;
    q->itemSize = itemSize;
    return q;
}
BaseType_t xQueueSend(QueueHandle_t q, const void *item, TickType_t ticks) {
    if (!q) return pdFALSE;
    std::unique_lock<std::mutex> lk(q->m);
    auto room = [&] { return q->items.size() < q->length; };
    if (ticks == portMAX_DELAY) q->cv.wait(lk, room);
    else if (!q->cv.wait_for(lk, std::chrono::milliseconds(ticks), room)) return pdFALSE;
    const uint8_t *p = (const uint8_t *)item;
    q->items.emplace_back(p, p + q->itemSize);
    q->cv.notify_all();
    return pdTRUE;
}
BaseType_t xQueueSendFromISR(QueueHandle_t q, const void *item, BaseType_t *woken) {
    if (woken) *woken = pdFALSE;
    return xQueueSend(q, item, 0);
}
BaseType_t xQueueReceive(QueueHandle_t q, void *item, TickType_t ticks) {
    if (!q) return pdFALSE;
    std::unique_lock<std::mutex> lk(q->m);
    auto ready = [&] { return !q->items.empty(); };
    if (ticks == portMAX_DELAY) q->cv.wait(lk, ready);
    else if (!q->cv.wait_for(lk, std::chrono::milliseconds(ticks), ready)) return pdFALSE;
    memcpy(item, q->items.front().data(), q->itemSize);
    q->items.pop_front();
    q->cv.notify_all();
    return pdTRUE;
}
BaseType_t xQueueReset(QueueHandle_t q) {
    if (!q) return pdFALSE;
    std::lock_guard<std::mutex> lk(q->m);
    q->items.clear();
    return pdTRUE;
}
UBaseType_t uxQueueMessagesWaiting(QueueHandle_t q) {
    if (!q) return 0;
    std::lock_guard<std::mutex> lk(q->m);
    return (UBaseType_t)q->items.size();
}
void vQueueDelete(QueueHandle_t) {}

} // extern "C"
