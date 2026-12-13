#include "busy.h"
#include "display.h"
#include <globals.h>
#include <new>

#if defined(HAS_WATCH_HOME)
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

namespace {
const int DOTS = 12;
const int RING_R = 46;
const int DOT_R = 7;
const int FRAME_MS = 80;

// Per-indicator state: two live indicators must not share a flag or a semaphore.
struct SpinState {
    volatile bool spinning;
    SemaphoreHandle_t finished;
};

inline int ringY() { return tftHeight / 2 - 24; }

// The head dot is the accent colour; the ones behind it fade into the background
void drawRing(int head) {
    for (int i = 0; i < DOTS; i++) {
        const int behind = (head - i + DOTS) % DOTS;
        const int level = behind < 8 ? 255 - behind * 30 : 30;
        const float a = i * 2 * PI / DOTS - PI / 2;
        tft.fillCircle(
            tftWidth / 2 + (int)lroundf(cosf(a) * RING_R),
            ringY() + (int)lroundf(sinf(a) * RING_R),
            DOT_R,
            blendColors(bruceConfig.bgColor, bruceConfig.priColor, level)
        );
    }
}

void spinTask(void *arg) {
    SpinState *st = (SpinState *)arg;
    int head = 0;
    while (st->spinning) {
        drawRing(head);
        head = (head + 1) % DOTS;
        vTaskDelay(pdMS_TO_TICKS(FRAME_MS));
    }
    xSemaphoreGive(st->finished);
    vTaskDelete(nullptr);
}
} // namespace

BusyIndicator::BusyIndicator(const String &text) {
    Serial.println("MESSAGE: " + text);
    String label = text;
    while (label.endsWith(".")) label.remove(label.length() - 1); // the ring says "wait"

    tft.fillScreen(bruceConfig.bgColor);
    tft.setTextSize(FM);
    tft.setTextColor(bruceConfig.priColor, bruceConfig.bgColor);
    tft.drawCentreString(label, tftWidth / 2, ringY() + RING_R + 34, 1);
    drawRing(0);

    SpinState *st = new (std::nothrow) SpinState{true, nullptr};
    if (!st) return; // no animation: the first frame stays up
    st->finished = xSemaphoreCreateBinary();
    if (!st->finished || xTaskCreate(spinTask, "busy", 4096, st, 1, nullptr) != pdPASS) {
        if (st->finished) vSemaphoreDelete(st->finished);
        delete st;
        return;
    }
    state = st;
    active = true;
}

void BusyIndicator::stop() {
    if (!active) return;
    active = false;
    SpinState *st = (SpinState *)state;
    state = nullptr;
    st->spinning = false;
    xSemaphoreTake(st->finished, portMAX_DELAY); // the task has drawn its last frame
    vSemaphoreDelete(st->finished);
    delete st;
}

void showAppLaunch(const String &label) {
    tft.fillScreen(bruceConfig.bgColor);
    drawRing(0); // one frame of the spinner: the head dot at the top, the tail fading back
    tft.setTextSize(FM);
    tft.setTextColor(bruceConfig.priColor, bruceConfig.bgColor);
    tft.drawCentreString(label, tftWidth / 2, ringY() + RING_R + 34, 1);
}

#else

BusyIndicator::BusyIndicator(const String &text) { displayTextLine(text); }
void BusyIndicator::stop() {}
void showAppLaunch(const String &) {}

#endif
