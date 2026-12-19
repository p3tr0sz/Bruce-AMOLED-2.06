#include "clock_apps.h"
#include "core/display.h"
#include "core/mykeyboard.h"
#include "core/utils.h"
#include "hal/inputs/gesture.h"
#include "modules/others/audio.h"
#include <globals.h>
#if defined(USE_CANVAS) && defined(CANVAS_FLUSH_TASK)
#include <canvas/Arduino_Canvas.h>
#endif

namespace {

constexpr int ALARM_MAX = 8;
constexpr int SNOOZE_MIN = 9;
constexpr uint8_t MAX_AUTO_SNOOZES = 3; // an alarm left ringing re-rings this many times, then stops
constexpr uint32_t RING_TIMEOUT_MS = 60000;
constexpr uint32_t TICK_PERIOD_MS = 250;

// ---- shared state, kept while the apps are closed ----
struct {
    bool running = false;
    uint32_t startMs = 0;
    uint32_t bankedMs = 0;
    uint8_t lapCount = 0;
    uint32_t laps[30];
} sw;

enum TimerState : uint8_t { T_IDLE, T_RUNNING, T_PAUSED };
struct {
    TimerState state = T_IDLE;
    uint32_t durationMs = 0;
    uint32_t endMs = 0;  // T_RUNNING: millis() when it ends
    uint32_t leftMs = 0; // T_PAUSED
} tmr;

struct {
    bool active = false;
    uint32_t dueMs = 0;
    uint8_t hour = 0, minute = 0;
    uint8_t autoCount = 0; // unanswered rings in a row
} snooze;

int32_t lastAlarmMinute = -1;
// The clock apps tick the engine themselves and redraw after a ring
bool s_inClockApp = false;
struct InClockApp {
    bool was = s_inClockApp;
    InClockApp() { s_inClockApp = true; }
    ~InClockApp() { s_inClockApp = was; }
};
TaskHandle_t mainTask = nullptr; // the task that runs the UI; learnt from clockEngineTick()
uint32_t lastTickMs = 0;
bool inRing = false;

struct tm clockNow() {
#if defined(HAS_RTC)
    return _rtc.getTimeStruct();
#else
    return rtc.getTimeStruct();
#endif
}

inline int screenH() {
#if defined(TOUCH_FOOTER_HEIGHT)
    return tftHeight + TOUCH_FOOTER_HEIGHT;
#else
    return tftHeight;
#endif
}

const uint8_t REPEAT_MASK[4] = {0x00, 0x7F, 0x3E, 0x41};
const char *REPEAT_NAME[4] = {"Once", "Every day", "Weekdays", "Weekends"};

String repeatName(uint8_t days) {
    for (int i = 0; i < 4; i++)
        if (REPEAT_MASK[i] == days) return REPEAT_NAME[i];
    return "Custom";
}

String hhmm(uint8_t h, uint8_t m) {
    char b[8];
    snprintf(b, sizeof(b), "%02d:%02d", h, m);
    return String(b);
}

// ---- tiny button toolkit: tap, or Next/Prev + Sel on boards without touch ----
struct Btn {
    int x, y, w, h;
    String label;
    bool primary = false;
};

int btnH() { return max(52, LH * FM + 26); }

void drawBtn(const Btn &b, bool focus, bool pressed = false) {
    const uint16_t fg = bruceConfig.priColor, bg = bruceConfig.bgColor;
    const bool fill = b.primary || pressed;
    tft.fillRoundRect(b.x, b.y, b.w, b.h, 14, fill ? fg : bg);
    tft.drawRoundRect(b.x, b.y, b.w, b.h, 14, fg);
    if (focus) tft.drawRoundRect(b.x + 3, b.y + 3, b.w - 6, b.h - 6, 11, fill ? bg : fg);
    int size = FM;
    while (size > 1 && (int)b.label.length() * LW * size > b.w - 12) size--;
    tft.setTextSize(size);
    tft.setTextColor(fill ? bg : fg, fill ? fg : bg);
    tft.drawCentreString(b.label, b.x + b.w / 2, b.y + (b.h - LH * size) / 2, 1);
}

void drawAll(const Btn *b, int n, int focus) {
    for (int i = 0; i < n; i++) drawBtn(b[i], i == focus);
}

// -1 nothing, -2 back, otherwise the index that was activated
int pollButtons(const Btn *b, int n, int &focus) {
    if (check(EscPress)) return -2;
    if (checkSwipe() == SWIPE_BACK) return -2;
    int tx, ty;
    if (takeTouch(tx, ty)) {
        for (int i = 0; i < n; i++) {
            if (tx < b[i].x || tx >= b[i].x + b[i].w || ty < b[i].y || ty >= b[i].y + b[i].h) continue;
            drawBtn(b[i], false, true);
            delay(70);
            drawBtn(b[i], i == focus);
            focus = i;
            return i;
        }
    }
    if (n > 0) {
        const int old = focus;
        if (check(NextPress) || check(DownPress)) focus = (focus + 1) % n;
        else if (check(PrevPress) || check(UpPress)) focus = (focus + n - 1) % n;
        if (old != focus) {
            drawBtn(b[old], false);
            drawBtn(b[focus], true);
        }
        if (check(SelPress)) return focus;
    }
    return -1;
}

// Screen scope: taps are hit-tested here rather than turned into keys
struct Scope {
    bool zones;
    Scope() : zones(touchZoneOutsideFooterEnabled) {
        touchZoneOutsideFooterEnabled = false;
        hal_touch_gesture_cancel();
        tft.fillScreen(bruceConfig.bgColor);
    }
    ~Scope() {
        touchZoneOutsideFooterEnabled = zones;
        hal_touch_gesture_cancel();
        tft.fillScreen(bruceConfig.bgColor);
    }
};

void title(const char *t) {
    tft.setTextSize(FM);
    tft.setTextColor(bruceConfig.secColor, bruceConfig.bgColor);
    tft.drawCentreString(t, tftWidth / 2, 14, 1);
}

int fitSize(int chars, int maxSize) {
    int s = maxSize;
    while (s > 1 && chars * LW * s > tftWidth - 24) s--;
    return s;
}

void bigText(const String &text, int y, int maxSize, uint16_t color) {
    const int s = fitSize(text.length(), maxSize);
    tft.setTextSize(s);
    tft.setTextColor(color, bruceConfig.bgColor);
    tft.fillRect(0, y, tftWidth, LH * s, bruceConfig.bgColor);
    tft.drawCentreString(text, tftWidth / 2, y, 1);
}

String hms(uint32_t totalSec) {
    char b[16];
    snprintf(b, sizeof(b), "%02u:%02u:%02u", (unsigned)(totalSec / 3600), (unsigned)(totalSec / 60 % 60), (unsigned)(totalSec % 60));
    return String(b);
}

// ---- ring screen ----
enum RingKind : uint8_t { RING_TIMER, RING_ALARM };

// With a PSRAM framebuffer, keep what was on screen and put it back after the ring: the ring can
// land in the middle of any app (via check()), and most apps only redraw what changes.
struct ScreenKeep {
#if defined(USE_CANVAS) && defined(CANVAS_FLUSH_TASK)
    uint16_t *copy = nullptr;
    size_t bytes = 0;
    uint16_t *fb() {
        auto *canvas = static_cast<Arduino_Canvas *>(tft.native());
        return canvas ? canvas->getFramebuffer() : nullptr;
    }
    ScreenKeep() {
        uint16_t *f = fb();
        if (!f) return;
        bytes = (size_t)tft.width() * tft.height() * sizeof(uint16_t);
        copy = (uint16_t *)ps_malloc(bytes);
        if (copy) memcpy(copy, f, bytes);
    }
    void restore() {
        uint16_t *f = fb();
        if (!copy || !f) return;
        memcpy(f, copy, bytes); // the flush task diffs the framebuffer, so it sends this itself
    }
    ~ScreenKeep() { free(copy); }
#else
    void restore() {}
#endif
};

void ring(RingKind kind, uint8_t hour, uint8_t minute) {
    inRing = true;
    ScreenKeep keep;
    wakeUpScreen(); // a dimmed or dark screen comes back before the buttons are drawn
    Scope scope;
    const int bh = btnH();
    const int gap = 12;
    const int sh = screenH();
    Btn btns[2];
    int n = 0;
    if (kind == RING_ALARM)
        btns[n++] = {20, sh - 2 * bh - gap - 30, tftWidth - 40, bh, "Snooze " + String(SNOOZE_MIN) + " min", false};
    btns[n++] = {20, sh - bh - 30, tftWidth - 40, bh, "Stop", true};
    title(kind == RING_ALARM ? "Alarm" : "Timer done");
    bigText(kind == RING_ALARM ? hhmm(hour, minute) : hms(tmr.durationMs / 1000), sh / 3, FG, bruceConfig.priColor);
    int focus = n - 1;
    drawAll(btns, n, focus);

    const uint32_t start = millis();
    uint32_t nextBeep = 0;
    int chosen = -1;
    while (millis() - start < RING_TIMEOUT_MS) {
        if (millis() >= nextBeep) {
            nextBeep = millis() + 1200;
            previousMillis = millis(); // keeps the screen from dimming while it rings
            _tone(2000, 200);
            _tone(2000, 200);
        }
        chosen = pollButtons(btns, n, focus);
        if (chosen != -1) break;
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    // "Snooze" is the first button of an alarm ring; Esc / swipe back / Stop all stop it.
    // An alarm nobody answered snoozes, as phones do, up to MAX_AUTO_SNOOZES times in a row;
    // a tap on Snooze always snoozes and starts the count again.
    bool doSnooze = false;
    if (kind == RING_ALARM) {
        if (chosen == 0) {
            snooze.autoCount = 0;
            doSnooze = true;
        } else if (chosen == -1 && snooze.autoCount < MAX_AUTO_SNOOZES) {
            snooze.autoCount++;
            doSnooze = true;
        } else {
            snooze.autoCount = 0; // Stop, or out of auto snoozes
        }
    }
    if (doSnooze) {
        snooze.active = true;
        snooze.dueMs = millis() + SNOOZE_MIN * 60000UL;
        snooze.hour = hour;
        snooze.minute = minute;
    }
    keep.restore();
    inRing = false;
}

// ---- Stopwatch ----
uint32_t swElapsed() { return sw.bankedMs + (sw.running ? millis() - sw.startMs : 0); }

String swFormat(uint32_t ms) {
    char b[16];
    uint32_t cs = ms / 100;
    if (ms >= 3600000UL) snprintf(b, sizeof(b), "%u:%02u:%02u", (unsigned)(ms / 3600000UL), (unsigned)(ms / 60000 % 60), (unsigned)(ms / 1000 % 60));
    else snprintf(b, sizeof(b), "%02u:%02u.%u", (unsigned)(ms / 60000), (unsigned)(ms / 1000 % 60), (unsigned)(cs % 10));
    return String(b);
}

} // namespace

void stopwatchApp() {
    InClockApp inApp;
    Scope scope;
    const int bh = btnH();
    const int sh = screenH();
    const int half = (tftWidth - 40 - 12) / 2;
    const int by = 70 + LH * FG + 36;
    Btn btns[2];
    int focus = 0;
    String lastShown = "";
    bool lastRunning = !sw.running;
    uint8_t lastLaps = 255;

    auto layout = [&]() {
        btns[0] = {20, by, half, bh, sw.running ? "Stop" : "Start", true};
        btns[1] = {20 + half + 12, by, half, bh, sw.running ? "Lap" : "Reset", false};
    };
    auto redraw = [&]() {
        tft.fillScreen(bruceConfig.bgColor);
        title("Stopwatch");
        layout();
        drawAll(btns, 2, focus);
        lastShown = "";
        lastLaps = 255;
    };
    redraw();

    for (;;) {
        if (clockEngineTick()) { // a timer or alarm rang over this screen
            redraw();
            hal_touch_gesture_cancel();
        }
        if (lastRunning != sw.running) {
            lastRunning = sw.running;
            layout();
            drawAll(btns, 2, focus);
        }
        String now = swFormat(swElapsed());
        if (now != lastShown) {
            lastShown = now;
            bigText(now, 70, FG, bruceConfig.priColor);
        }
        if (lastLaps != sw.lapCount) {
            lastLaps = sw.lapCount;
            const int top = by + bh + 20;
            tft.fillRect(0, top, tftWidth, sh - top, bruceConfig.bgColor);
            tft.setTextSize(FP);
            tft.setTextColor(bruceConfig.secColor, bruceConfig.bgColor);
            const int rows = max(0, min<int>(sw.lapCount, (sh - top) / (LH * FP + 6) - 1));
            for (int i = 0; i < rows; i++) {
                const int idx = sw.lapCount - 1 - i;
                const uint32_t split = sw.laps[idx] - (idx ? sw.laps[idx - 1] : 0);
                String row = "#" + String(idx + 1) + "  " + swFormat(split) + "  " + swFormat(sw.laps[idx]);
                tft.drawString(row, 20, top + i * (LH * FP + 6), 1);
            }
        }
        const int r = pollButtons(btns, 2, focus);
        if (r == -2) break;
        if (r == 0) {
            if (sw.running) {
                sw.bankedMs = swElapsed();
                sw.running = false;
            } else {
                sw.startMs = millis();
                sw.running = true;
            }
        } else if (r == 1) {
            if (sw.running) {
                if (sw.lapCount < 30) sw.laps[sw.lapCount++] = swElapsed();
            } else {
                sw.bankedMs = 0;
                sw.lapCount = 0;
                lastShown = "";
            }
        }
        vTaskDelay(pdMS_TO_TICKS(40));
    }
}

// ---- Timer ----
namespace {
uint32_t timerLeft() {
    if (tmr.state == T_PAUSED) return tmr.leftMs;
    if (tmr.state != T_RUNNING) return 0;
    const int32_t left = (int32_t)(tmr.endMs - millis());
    return left > 0 ? (uint32_t)left : 0;
}
void timerStart(uint32_t ms) {
    tmr.durationMs = ms;
    tmr.endMs = millis() + ms;
    tmr.state = T_RUNNING;
}
const uint16_t PRESET_MIN[6] = {1, 3, 5, 10, 15, 30};
} // namespace

void timerApp() {
    InClockApp inApp;
    Scope scope;
    const int bh = btnH();
    const int sh = screenH();
    Btn btns[8];
    int n = 0, focus = 0;
    TimerState shownState = (TimerState)255;
    String lastShown = "";

    auto build = [&]() {
        tft.fillScreen(bruceConfig.bgColor);
        title("Timer");
        n = 0;
        if (tmr.state == T_IDLE) {
            const int cw = (tftWidth - 40 - 12) / 2;
            const int top = 70;
            for (int i = 0; i < 6; i++) {
                btns[n++] = {20 + (i % 2) * (cw + 12), top + (i / 2) * (bh + 12), cw, bh, String(PRESET_MIN[i]) + " min", false};
            }
            btns[n++] = {20, top + 3 * (bh + 12), tftWidth - 40, bh, "Custom", true};
        } else {
            const int half = (tftWidth - 40 - 12) / 2;
            const int by = 70 + LH * FG + 36;
            btns[n++] = {20, by, half, bh, tmr.state == T_RUNNING ? "Pause" : "Resume", true};
            btns[n++] = {20 + half + 12, by, half, bh, "Cancel", false};
        }
        if (focus >= n) focus = 0;
        drawAll(btns, n, focus);
        shownState = tmr.state;
        lastShown = "";
    };
    build();

    for (;;) {
        if (clockEngineTick()) {
            build();
            hal_touch_gesture_cancel();
        }
        if (shownState != tmr.state) build();
        if (tmr.state != T_IDLE) {
            const String t = hms((timerLeft() + 999) / 1000);
            if (t != lastShown) {
                lastShown = t;
                bigText(t, 70, FG, bruceConfig.priColor);
            }
        }
        const int r = pollButtons(btns, n, focus);
        if (r == -2) break;
        if (r >= 0) {
            if (tmr.state == T_IDLE) {
                if (r < 6) {
                    timerStart(PRESET_MIN[r] * 60000UL);
                } else {
                    String v = num_keyboard("", 3, "Minutes:");
                    if (v != "\x1B") {
                        const long m = v.toInt();
                        if (m > 0 && m <= 999) timerStart((uint32_t)m * 60000UL);
                    }
                    touchZoneOutsideFooterEnabled = false;
                    build();
                    hal_touch_gesture_cancel();
                }
            } else if (r == 0) {
                if (tmr.state == T_RUNNING) {
                    tmr.leftMs = timerLeft();
                    tmr.state = T_PAUSED;
                } else {
                    tmr.endMs = millis() + tmr.leftMs;
                    tmr.state = T_RUNNING;
                }
                build();
            } else {
                tmr.state = T_IDLE;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(40));
    }
}

// ---- Alarm ----
namespace {

int32_t secondsUntil(const BruceConfig::AlarmEntry &a, const struct tm &now) {
    if (!a.enabled) return -1;
    const int32_t nowSec = now.tm_hour * 3600 + now.tm_min * 60 + now.tm_sec;
    const int32_t atSec = a.hour * 3600 + a.minute * 60;
    for (int d = 0; d <= 7; d++) {
        if (d == 0 && atSec <= now.tm_hour * 3600 + now.tm_min * 60) continue; // this minute has passed
        const int wday = (now.tm_wday + d) % 7;
        if (a.days == 0 || (a.days & (1 << wday))) return d * 86400 + atSec - nowSec;
    }
    return -1;
}

void toastRingsIn(const BruceConfig::AlarmEntry &a) {
    const int32_t s = secondsUntil(a, clockNow());
    if (s < 0) return;
    const int32_t m = (s + 59) / 60;
    String t = "Rings in ";
    if (m >= 1440) t += String(m / 1440) + " d ";
    if (m % 1440 >= 60) t += String(m % 1440 / 60) + " h ";
    t += String(m % 60) + " min";
    displayInfo(t.c_str());
    delay(900);
}

// Returns true when saved or deleted (list changed)
bool editAlarm(int index) {
    std::vector<BruceConfig::AlarmEntry> list = bruceConfig.alarms;
    const bool isNew = index < 0 || index >= (int)list.size();
    BruceConfig::AlarmEntry a;
    if (isNew) {
        const struct tm t = clockNow();
        a.hour = (t.tm_hour + 1) % 24;
        a.minute = 0;
    } else {
        a = list[index];
    }
    a.enabled = true;

    Scope scope;
    const int bh = btnH();
    const int sh = screenH();
    const int cw = (tftWidth - 40 - 12) / 2;
    const int top = sh / 4 + 20;
    Btn btns[7] = {
        {20, top, cw, bh, "Hour -", false},
        {20 + cw + 12, top, cw, bh, "Hour +", false},
        {20, top + bh + 10, cw, bh, "Min -", false},
        {20 + cw + 12, top + bh + 10, cw, bh, "Min +", false},
        {20, top + 2 * (bh + 10), tftWidth - 40, bh, "", false},
        {20, top + 3 * (bh + 10), cw, bh, isNew ? "Cancel" : "Delete", false},
        {20 + cw + 12, top + 3 * (bh + 10), cw, bh, "Save", true},
    };
    const int nb = 7;
    int focus = 6;
    auto draw = [&]() {
        tft.fillScreen(bruceConfig.bgColor);
        title(isNew ? "New alarm" : "Edit alarm");
        bigText(hhmm(a.hour, a.minute), 60, FG, bruceConfig.priColor);
        btns[4].label = "Repeat: " + repeatName(a.days);
        drawAll(btns, nb, focus);
    };
    draw();
    for (;;) {
        if (clockEngineTick()) {
            draw();
            hal_touch_gesture_cancel();
        }
        const int r = pollButtons(btns, nb, focus);
        if (r == -2) return false;
        if (r < 0) {
            vTaskDelay(pdMS_TO_TICKS(30));
            continue;
        }
        if (r == 0) a.hour = (a.hour + 23) % 24;
        else if (r == 1) a.hour = (a.hour + 1) % 24;
        else if (r == 2) a.minute = (a.minute + 59) % 60;
        else if (r == 3) a.minute = (a.minute + 1) % 60;
        else if (r == 4) {
            int cur = 0;
            for (int i = 0; i < 4; i++)
                if (REPEAT_MASK[i] == a.days) cur = i;
            a.days = REPEAT_MASK[(cur + 1) % 4];
        } else if (r == 5) {
            if (isNew) return false;
            list.erase(list.begin() + index);
            bruceConfig.setAlarms(list);
            return true;
        } else if (r == 6) {
            if (isNew) list.push_back(a);
            else list[index] = a;
            bruceConfig.setAlarms(list);
            toastRingsIn(a);
            return true;
        }
        const bool all = r < 5;
        if (all || r == 4) {
            bigText(hhmm(a.hour, a.minute), 60, FG, bruceConfig.priColor);
            btns[4].label = "Repeat: " + repeatName(a.days);
            drawBtn(btns[4], focus == 4);
        }
        if (r == 5 || r == 6) draw();
    }
}

} // namespace

void alarmApp() {
    InClockApp inApp;
    Scope scope;
    const int bh = btnH();
    const int sh = screenH();
    const int rowH = bh;
    const int top = 56;
    const int maxRows = max(1, min(ALARM_MAX, (sh - top - bh - 24) / (rowH + 8)));
    const int toggleW = 120;
    std::vector<Btn> btns;
    int focus = 0;

    auto build = [&]() {
        tft.fillScreen(bruceConfig.bgColor);
        title("Alarm");
        btns.clear();
        const auto &list = bruceConfig.alarms;
        const int shown = min<int>(list.size(), maxRows);
        for (int i = 0; i < shown; i++) {
            const int y = top + i * (rowH + 8);
            btns.push_back({20, y, tftWidth - 40 - toggleW - 8, rowH, hhmm(list[i].hour, list[i].minute) + " " + repeatName(list[i].days), false});
            btns.push_back({tftWidth - 20 - toggleW, y, toggleW, rowH, list[i].enabled ? "ON" : "OFF", list[i].enabled});
        }
        const int addY = top + shown * (rowH + 8) + 4;
        if ((int)list.size() < maxRows) btns.push_back({20, addY, tftWidth - 40, bh, "+ Add alarm", true});
        if (focus >= (int)btns.size()) focus = 0;
        drawAll(btns.data(), btns.size(), focus);
        if (list.empty()) {
            tft.setTextSize(FP);
            tft.setTextColor(bruceConfig.secColor, bruceConfig.bgColor);
            tft.drawCentreString("No alarms", tftWidth / 2, addY + bh + 20, 1);
        }
    };
    build();

    for (;;) {
        if (clockEngineTick()) {
            build();
            hal_touch_gesture_cancel();
        }
        const int r = pollButtons(btns.data(), btns.size(), focus);
        if (r == -2) break;
        if (r >= 0) {
            const int count = min<int>(bruceConfig.alarms.size(), maxRows);
            if (r < count * 2) {
                const int idx = r / 2;
                if (r % 2 == 1) { // toggle
                    auto list = bruceConfig.alarms;
                    list[idx].enabled = !list[idx].enabled;
                    bruceConfig.setAlarms(list);
                    if (list[idx].enabled) toastRingsIn(list[idx]);
                } else {
                    editAlarm(idx);
                }
            } else {
                editAlarm(-1);
            }
            touchZoneOutsideFooterEnabled = false;
            build();
            hal_touch_gesture_cancel();
        }
        vTaskDelay(pdMS_TO_TICKS(40));
    }
}

// ---- engine ----
bool clockEngineTick() {
    if (inRing) return false;
    if (!mainTask) mainTask = xTaskGetCurrentTaskHandle(); // first caller is the UI loop
    const uint32_t ms = millis();
    if (ms - lastTickMs < TICK_PERIOD_MS) return false;
    lastTickMs = ms;

    if (tmr.state == T_RUNNING && timerLeft() == 0) {
        tmr.state = T_IDLE;
        ring(RING_TIMER, 0, 0);
        return true;
    }
    if (snooze.active && (int32_t)(snooze.dueMs - ms) <= 0) {
        snooze.active = false;
        ring(RING_ALARM, snooze.hour, snooze.minute);
        return true;
    }
    if (bruceConfig.alarms.empty()) return false;
    if (!clock_set) return false;
    const struct tm now = clockNow();
    const int32_t minute = now.tm_yday * 1440 + now.tm_hour * 60 + now.tm_min;
    if (minute == lastAlarmMinute) return false;
    const bool first = lastAlarmMinute < 0;
    lastAlarmMinute = minute;
    if (first) return false;
    auto list = bruceConfig.alarms;
    for (size_t i = 0; i < list.size(); i++) {
        auto &a = list[i];
        if (!a.enabled || a.hour != now.tm_hour || a.minute != now.tm_min) continue;
        if (a.days && !(a.days & (1 << now.tm_wday))) continue;
        if (!a.days) { // "Once" turns itself off
            a.enabled = false;
            bruceConfig.setAlarms(list);
        }
        ring(RING_ALARM, a.hour, a.minute);
        return true;
    }
    return false;
}

// Rings from inside apps that only poll buttons. ring() restores the framebuffer where there is
// one; elsewhere the app's screen is stale until it next redraws, which beats a silent alarm.
void clockServiceFromCheck() {
    if (inRing || s_inClockApp || !mainTask) return;
    if (millis() - lastTickMs < TICK_PERIOD_MS) return;
    if (xTaskGetCurrentTaskHandle() != mainTask) return;
    clockEngineTick();
}
