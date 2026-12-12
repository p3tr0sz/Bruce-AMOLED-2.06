#include "gesture.h"

#include "globals.h"

#include "core/display.h" // wakeUpScreen()
#include "core/utils.h"   // touchHeatMap()

#if defined(HAS_TOUCH)

namespace {

// Distances are fractions of the shorter screen side, so they mean the same
// finger travel on any panel (the numbers in comments are for 410 px).
inline int shortSide() { return tftWidth < tftHeight ? tftWidth : tftHeight; }
inline int tapSlop() { return max(8, shortSide() / 22); }     // 18 px: still a tap
inline int swipeStart() { return max(16, shortSide() / 11); } // 37 px: now a swipe
inline int swipeStep() { return max(24, shortSide() / 6); }   // 68 px: one more step
inline int backEdge() { return max(16, shortSide() / 8); }    // 51 px: left edge strip

const uint32_t HOLD_MS = 450;        // resting this long is press & hold
const uint32_t HOLD_REPEAT_MS = 180; // repeat rate while held
const uint32_t RELEASE_MS = 40;      // no contact for this long is a lift
const uint32_t RAW_REPEAT_MS = 50;   // raw mode: rate of the position updates

enum Phase : uint8_t { IDLE, PENDING, HOLDING, DRAG_V, DRAG_H, SWALLOWED };

Phase phase = IDLE;
int16_t startX, startY;  // where the finger landed
int16_t lastX, lastY;    // where it is now
int16_t anchorY;         // vertical travel is measured from here
int16_t nextStep;        // travel that fires the next vertical step
bool horizontalFired;    // one horizontal swipe per touch
uint32_t downMs, contactMs, holdMs;
volatile bool cancelRequested = false; // set from other tasks, taken by the input task
volatile bool rawMode = false;

void sendTap(int16_t x, int16_t y) {
    touchPoint.x = x;
    touchPoint.y = y;
    touchPoint.pressed = true;
    AnyKeyPress = true;
    touchHeatMap(touchPoint);
}

void sendSwipe(TouchSwipe dir) {
    previousMillis = millis(); // counts as activity for the screen timeout
    touchSwipe = dir;
    AnyKeyPress = true;
    // Back works everywhere, like the Esc key.
    if (dir == SWIPE_BACK) EscPress = true;
    // Screens that read raw taps (touchZoneOutsideFooterEnabled off) read raw
    // swipes too. Everything else gets the swipe as the navigation keys it
    // already understands.
    if (!touchZoneOutsideFooterEnabled) return;
    if (dir == SWIPE_UP || dir == SWIPE_LEFT) NextPress = true;
    else if (dir == SWIPE_DOWN || dir == SWIPE_RIGHT) PrevPress = true;
}

} // namespace

void hal_touch_gesture_feed(bool down, const BruceTouchPoint &t) {
    const uint32_t now = millis();

    if (cancelRequested) {
        cancelRequested = false;
        if (phase != IDLE) phase = SWALLOWED;
    }

    if (!down) {
        if (phase == IDLE || now - contactMs < RELEASE_MS) return;
        // Lifted. A finger that neither travelled nor rested was a tap.
        if (phase == PENDING) sendTap(startX, startY);
        phase = IDLE;
        return;
    }

    contactMs = now;
    lastX = t.x;
    lastY = t.y;

    if (phase == IDLE) {
        startX = lastX;
        startY = lastY;
        downMs = now;
        // The touch that wakes a dark screen does nothing else.
        phase = wakeUpScreen() ? SWALLOWED : PENDING;
        return;
    }
    if (phase == SWALLOWED) return;

    const int dx = lastX - startX;
    const int dy = lastY - startY;

    if (phase == PENDING && rawMode) {
        phase = HOLDING;
        holdMs = now;
        sendTap(lastX, lastY);
        return;
    }
    if (phase == PENDING) {
        if (abs(dx) > tapSlop() || abs(dy) > tapSlop()) {
            phase = abs(dx) > abs(dy) ? DRAG_H : DRAG_V;
            anchorY = startY;
            nextStep = swipeStart();
            horizontalFired = false;
        } else if (now - downMs >= HOLD_MS) {
            phase = HOLDING;
            holdMs = now;
            sendTap(lastX, lastY);
            return;
        }
    }

    if (phase == HOLDING) {
        if (now - holdMs >= (rawMode ? RAW_REPEAT_MS : HOLD_REPEAT_MS)) {
            holdMs = now;
            sendTap(lastX, lastY);
        }
    } else if (phase == DRAG_V) {
        const int travel = lastY - anchorY;
        if (abs(travel) >= nextStep) {
            anchorY += travel < 0 ? -nextStep : nextStep;
            nextStep = swipeStep();
            sendSwipe(travel < 0 ? SWIPE_UP : SWIPE_DOWN);
        }
    } else if (phase == DRAG_H) {
        if (!horizontalFired && abs(dx) >= swipeStart()) {
            horizontalFired = true;
            if (dx < 0) sendSwipe(SWIPE_LEFT);
            else sendSwipe(startX < backEdge() ? SWIPE_BACK : SWIPE_RIGHT);
        }
    }
}

void hal_touch_gesture_cancel() {
    cancelRequested = true;
    touchPoint.pressed = false;
    touchSwipe = 0;
}

void hal_touch_gesture_raw(bool on) { rawMode = on; }

#else
void hal_touch_gesture_feed(bool, const BruceTouchPoint &) {}
void hal_touch_gesture_raw(bool) {}
void hal_touch_gesture_cancel() {}
#endif
