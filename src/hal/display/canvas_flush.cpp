#include "canvas_flush.h"

#if defined(CANVAS_FLUSH_TASK)

#include <atomic>
#include <canvas/Arduino_Canvas.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <globals.h>

#define POLL_ACTIVE_MS 25 // while the screen is changing
#define POLL_IDLE_MS 100  // after IDLE_AFTER_MS without a change
#define IDLE_AFTER_MS 2000

// A band is the unit that is compared and sent. Reading the whole framebuffer
// back from PSRAM takes about 17 ms on an ESP32-S3 (410x502), too much to do
// every pass, so a pass reads every PHASES-th row of each band, a different
// set each time. A change at least PHASES rows high is seen by the first pass
// after it, anything thinner within PHASES passes.
#define BAND_ROWS 32
#define MAX_BANDS 32
#define PHASES 4

static TaskHandle_t taskHandle = nullptr;
static void (*brightnessFn)(uint8_t) = nullptr;
static std::atomic<int16_t> pendingBrightness{-1};
static std::atomic<bool> wake{false};
static std::atomic<bool> resendAll{false};
static SemaphoreHandle_t busLock = nullptr; // held while the task writes to the panel

// Hash of the rows of one band that belong to a phase
static uint32_t bandHash(const uint16_t *band, int w, int rows, int phase) {
    uint32_t h = 0x811C9DC5;
    for (int y = phase; y < rows; y += PHASES) {
        const uint16_t *px = band + (size_t)y * w;
        const uint32_t *p = reinterpret_cast<const uint32_t *>(px);
        for (int n = w / 2; n > 0; n--) h = (h ^ *p++) * 0x9E3779B1;
        if (w & 1) h = (h ^ px[w - 1]) * 0x9E3779B1;
    }
    return h;
}

static void flushTask(void *) {
    static uint32_t shown[MAX_BANDS][PHASES];
    // What goes to the panel is a copy of the changed bands, and the hashes are taken from
    // that copy. Hashing the live framebuffer and then sending it loses a redraw: with a row
    // hashed, cleared by the main task just as it is sent, and drawn again the same, the
    // panel has the cleared row while the hash says it is up to date, for good.
    static uint16_t *staged = nullptr;
    static size_t stagedPixels = 0;
    static size_t stagedTriedPixels = 0; // size last attempted, so a failed alloc is not retried every frame
    bool first = true;
    int phase = 0;
    unsigned long lastChange = millis();
#if defined(CANVAS_FLUSH_PERF_LOG)
    unsigned long perfAt = millis(), hashUs = 0, sendUs = 0;
    unsigned passes = 0, sends = 0, rowsSent = 0;
#endif
    for (;;) {
        const bool idle = millis() - lastChange > IDLE_AFTER_MS;
        vTaskDelay(pdMS_TO_TICKS(idle ? POLL_IDLE_MS : POLL_ACTIVE_MS));
        if (wake.exchange(false)) lastChange = millis();

        const int16_t bright = pendingBrightness.exchange(-1);
        if (bright >= 0 && brightnessFn) {
            xSemaphoreTake(busLock, portMAX_DELAY);
            brightnessFn((uint8_t)bright);
            xSemaphoreGive(busLock);
        }
        if (resendAll.exchange(false)) first = true;

        auto *canvas = static_cast<Arduino_Canvas *>(tft.native());
        Arduino_GFX *out = tft.outputDriver();
        uint16_t *fb = canvas ? canvas->getFramebuffer() : nullptr;
        if (!fb || !out) continue;
        // The framebuffer is laid out as the canvas was created, whatever its
        // rotation is now; that is also what the output driver is sent.
        const int w = canvas->getRotation() & 1 ? canvas->height() : canvas->width();
        const int h = canvas->getRotation() & 1 ? canvas->width() : canvas->height();
        // The last band takes the rows left over, so no band is ever one row
        // high (the CO5300 ignores a one-row window).
        int bands = h / BAND_ROWS;
        if (bands < 1) bands = 1;
        if (bands > MAX_BANDS) bands = MAX_BANDS;
        auto bandTop = [&](int i) { return i * BAND_ROWS; };
        auto bandEnd = [&](int i) { return i == bands - 1 ? h : (i + 1) * BAND_ROWS; };

#if defined(CANVAS_FLUSH_PERF_LOG)
        const unsigned long t0 = micros();
#endif
        if (stagedPixels != (size_t)w * h && stagedTriedPixels != (size_t)w * h) {
            free(staged);
            staged = static_cast<uint16_t *>(ps_malloc((size_t)w * h * sizeof(uint16_t)));
            stagedTriedPixels = (size_t)w * h;
            stagedPixels = staged ? (size_t)w * h : 0;
            first = true;
        }
        // Without the copy (no memory) the live framebuffer is sent, as before
        const uint16_t *src = staged ? staged : fb;

        uint32_t dirty = 0;
        for (int i = 0; i < bands; i++) {
            const uint16_t *band = fb + (size_t)bandTop(i) * w;
            const int rows = bandEnd(i) - bandTop(i);
            if (!first && bandHash(band, w, rows, phase) == shown[i][phase]) continue;
            dirty |= 1UL << i;
            if (staged) {
                uint16_t *copy = staged + (size_t)bandTop(i) * w;
                memcpy(copy, band, (size_t)rows * w * sizeof(uint16_t));
                band = copy;
            }
            for (int p = 0; p < PHASES; p++) shown[i][p] = bandHash(band, w, rows, p);
        }
        phase = (phase + 1) % PHASES;
#if defined(CANVAS_FLUSH_PERF_LOG)
        const unsigned long t1 = micros();
        hashUs += t1 - t0;
        passes++;
#endif
        if (!dirty) {
#if defined(CANVAS_FLUSH_PERF_LOG)
            goto perf;
#else
            continue;
#endif
        }

        // Each run of neighbouring changed bands goes out as one window. The
        // display lock is not held, so drawing carries on meanwhile.
        xSemaphoreTake(busLock, portMAX_DELAY);
        for (int i = 0; i < bands;) {
            if (!(dirty & (1UL << i))) {
                i++;
                continue;
            }
            int j = i;
            while (j + 1 < bands && (dirty & (1UL << (j + 1)))) j++;
            const int y0 = bandTop(i), y1 = bandEnd(j);
            out->draw16bitRGBBitmap(0, y0, const_cast<uint16_t *>(src) + (size_t)y0 * w, w, y1 - y0);
#if defined(CANVAS_FLUSH_PERF_LOG)
            rowsSent += y1 - y0;
#endif
            i = j + 1;
        }
        xSemaphoreGive(busLock);
        first = false;
        lastChange = millis();
#if defined(CANVAS_FLUSH_PERF_LOG)
        sendUs += micros() - t1;
        sends++;
    perf:
        if (millis() - perfAt >= 2000) {
            if (sends)
                Serial.printf(
                    "[CANVAS] passes=%u hash=%lums sends=%u rows=%u send=%lums\n", passes,
                    hashUs / 1000, sends, rowsSent, sendUs / 1000
                );
            perfAt = millis();
            hashUs = sendUs = 0;
            passes = sends = rowsSent = 0;
        }
#endif
    }
}

void hal_canvas_flush_start(void (*setPanelBrightness)(uint8_t value)) {
    if (taskHandle) return;
    brightnessFn = setPanelBrightness;
    busLock = xSemaphoreCreateMutex();
    // Same priority as the loop task: a full frame is ~412 kB over QSPI and
    // must not starve the InputHandler task (2).
    xTaskCreate(flushTask, "canvasFlush", 4096, nullptr, 1, &taskHandle);
}

bool hal_canvas_flush_brightness(uint8_t value) {
    if (!taskHandle || !brightnessFn) return false;
    pendingBrightness.store(value);
    wake.store(true);
    return true;
}

void hal_canvas_flush_wake() { wake.store(true); }

CanvasFlushPause::CanvasFlushPause() {
    if (busLock) xSemaphoreTake(busLock, portMAX_DELAY);
}

CanvasFlushPause::~CanvasFlushPause() {
    if (!busLock) return;
    resendAll.store(true);
    wake.store(true);
    xSemaphoreGive(busLock);
}

#endif
