#include "busy.h"
#include "display.h"
#include <globals.h>

#if defined(HAS_WATCH_HOME)
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

namespace {
const int DOTS = 12;
const int RING_R = 46;
const int DOT_R = 7;
const int FRAME_MS = 80;

volatile bool spinning = false;
SemaphoreHandle_t finished = nullptr;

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

void spinTask(void *) {
    int head = 0;
    while (spinning) {
        drawRing(head);
        head = (head + 1) % DOTS;
        vTaskDelay(pdMS_TO_TICKS(FRAME_MS));
    }
    xSemaphoreGive(finished);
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

    if (finished == nullptr) finished = xSemaphoreCreateBinary();
    spinning = true;
    if (xTaskCreate(spinTask, "busy", 4096, nullptr, 1, nullptr) == pdPASS) active = true;
    else spinning = false; // no task: the first frame stays up
}

void BusyIndicator::stop() {
    if (!active) return;
    active = false;
    spinning = false;
    xSemaphoreTake(finished, portMAX_DELAY); // the task has drawn its last frame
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
