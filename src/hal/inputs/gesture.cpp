#include "gesture.h"

#include "globals.h"

#include "core/display.h" // wakeUpScreen()
#include "core/utils.h"   // touchHeatMap()

volatile bool touchSwipeRightIsBack = SWIPE_RIGHT_IS_BACK_DEFAULT;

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

// (PascalCase: the ESP-IDF headers already use some of these words in capitals)
enum class Phase : uint8_t { Idle, Pending, Holding, DragV, DragH, Swallowed };

Phase phase = Phase::Idle;
int16_t startX, startY;  // where the finger landed
int16_t lastX, lastY;    // where it is now
int16_t anchorY;         // vertical travel is measured from here
int16_t nextStep;        // travel that fires the next vertical step
bool horizontalFired;    // one horizontal swipe per touch
uint32_t downMs, contactMs, holdMs;
volatile bool cancelRequested = false; // set from other tasks, taken by the input task
volatile bool rawMode = false;
uint8_t sent; // TouchGestureEvent: what went out during this feed

void sendTap(int16_t x, int16_t y) {
    sent = GESTURE_TAP;
    touchPoint.x = x;
    touchPoint.y = y;
    touchPoint.pressed = true;
    AnyKeyPress = true;
    touchHeatMap(touchPoint);
}

void sendSwipe(TouchSwipe dir) {
    if (dir == SWIPE_RIGHT && touchSwipeRightIsBack) dir = SWIPE_BACK;
    sent = dir == SWIPE_BACK ? GESTURE_BACK : GESTURE_SWIPE;
    previousMillis = millis(); // counts as activity for the screen timeout
    touchSwipe = dir;
    AnyKeyPress = true;
    // Back works everywhere, like the Esc key.
    if (dir == SWIPE_BACK) {
        EscPress = true;
        return;
    }
    // Screens that read raw taps (touchZoneOutsideFooterEnabled off) read raw
    // swipes too. Everything else gets the swipe as the navigation keys it
    // already understands.
    if (!touchZoneOutsideFooterEnabled) return;
    if (dir == SWIPE_UP || dir == SWIPE_LEFT) NextPress = true;
    else if (dir == SWIPE_DOWN || dir == SWIPE_RIGHT) PrevPress = true;
}

} // namespace

static void feed(bool down, const BruceTouchPoint &t) {
    const uint32_t now = millis();

    if (cancelRequested) {
        cancelRequested = false;
        if (phase != Phase::Idle) phase = Phase::Swallowed;
    }

    if (!down) {
        if (phase == Phase::Idle || now - contactMs < RELEASE_MS) return;
        // Lifted. A finger that neither travelled nor rested was a tap.
        if (phase == Phase::Pending) sendTap(startX, startY);
        phase = Phase::Idle;
        return;
    }

    contactMs = now;
    lastX = t.x;
    lastY = t.y;

    if (phase == Phase::Idle) {
        startX = lastX;
        startY = lastY;
        downMs = now;
        // The touch that wakes a dark screen does nothing else.
        phase = wakeUpScreen() ? Phase::Swallowed : Phase::Pending;
        return;
    }
    if (phase == Phase::Swallowed) return;

    const int dx = lastX - startX;
    const int dy = lastY - startY;

    if (phase == Phase::Pending && rawMode) {
        phase = Phase::Holding;
        holdMs = now;
        sendTap(lastX, lastY);
        return;
    }
    if (phase == Phase::Pending) {
        if (abs(dx) > tapSlop() || abs(dy) > tapSlop()) {
            phase = abs(dx) > abs(dy) ? Phase::DragH : Phase::DragV;
            anchorY = startY;
            nextStep = swipeStart();
            horizontalFired = false;
        } else if (now - downMs >= HOLD_MS) {
            phase = Phase::Holding;
            holdMs = now;
            sendTap(lastX, lastY);
            return;
        }
    }

    if (phase == Phase::Holding) {
        if (now - holdMs >= (rawMode ? RAW_REPEAT_MS : HOLD_REPEAT_MS)) {
            holdMs = now;
            sendTap(lastX, lastY);
        }
    } else if (phase == Phase::DragV) {
        const int travel = lastY - anchorY;
        if (abs(travel) >= nextStep) {
            anchorY += travel < 0 ? -nextStep : nextStep;
            nextStep = swipeStep();
            sendSwipe(travel < 0 ? SWIPE_UP : SWIPE_DOWN);
        }
    } else if (phase == Phase::DragH) {
        if (!horizontalFired && abs(dx) >= swipeStart()) {
            horizontalFired = true;
            if (dx < 0) sendSwipe(SWIPE_LEFT);
            else sendSwipe(startX < backEdge() ? SWIPE_BACK : SWIPE_RIGHT);
        }
    }
}

uint8_t hal_touch_gesture_feed(bool down, const BruceTouchPoint &t) {
    sent = GESTURE_NONE;
    feed(down, t);
    return sent;
}

void hal_touch_gesture_cancel() {
    cancelRequested = true;
    touchPoint.pressed = false;
    touchSwipe = 0;
}

void hal_touch_gesture_raw(bool on) { rawMode = on; }

#else
uint8_t hal_touch_gesture_feed(bool, const BruceTouchPoint &) { return GESTURE_NONE; }
void hal_touch_gesture_raw(bool) {}
void hal_touch_gesture_cancel() {}
#endif
