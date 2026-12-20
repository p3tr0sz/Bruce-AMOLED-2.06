#ifndef __CLOCK_LOGIC_H__
#define __CLOCK_LOGIC_H__

// Pure clock-engine rules, free of Arduino and the display, so the native unit tests
// (test/test_clock_logic) can exercise them on the host.

#include <stdint.h>
#include <time.h>

namespace clocklogic {

constexpr uint8_t MAX_AUTO_SNOOZES = 3; // an alarm left ringing re-rings this many times, then stops

struct Alarm {
    uint8_t hour;
    uint8_t minute;
    uint8_t days; // bit n = weekday n (0 = Sunday); 0 = once
    bool enabled;
};

// Seconds from `now` until the alarm next rings; -1 when disabled or it never rings.
// The current minute counts as passed.
inline int32_t secondsUntil(const Alarm &a, const struct tm &now) {
    if (!a.enabled) return -1;
    const int32_t nowSec = now.tm_hour * 3600 + now.tm_min * 60 + now.tm_sec;
    const int32_t atSec = a.hour * 3600 + a.minute * 60;
    for (int d = 0; d <= 7; d++) {
        if (d == 0 && atSec <= now.tm_hour * 3600 + now.tm_min * 60) continue;
        const int wday = (now.tm_wday + d) % 7;
        if (a.days == 0 || (a.days & (1 << wday))) return d * 86400 + atSec - nowSec;
    }
    return -1;
}

// True when the alarm should ring in the minute `now` falls in.
inline bool dueAt(const Alarm &a, const struct tm &now) {
    if (!a.enabled || a.hour != now.tm_hour || a.minute != now.tm_min) return false;
    return !a.days || (a.days & (1 << now.tm_wday));
}

// A key that changes once a minute, so each alarm minute is checked once.
inline int32_t minuteKey(const struct tm &now) {
    return now.tm_yday * 1440 + now.tm_hour * 60 + now.tm_min;
}

// What happens after an alarm ring. chosen: 0 = Snooze tapped, -1 = nobody answered (timed out),
// anything else = Stop. Updates the count of unanswered rings in a row; returns true to snooze.
inline bool afterAlarmRing(int chosen, uint8_t &autoCount) {
    if (chosen == 0) {
        autoCount = 0;
        return true;
    }
    if (chosen == -1 && autoCount < MAX_AUTO_SNOOZES) {
        autoCount++;
        return true;
    }
    autoCount = 0; // Stop, or out of auto snoozes
    return false;
}

// Milliseconds left until endMs, safe across millis() wrap-around; 0 once due.
inline uint32_t msLeft(uint32_t endMs, uint32_t nowMs) {
    const int32_t left = (int32_t)(endMs - nowMs);
    return left > 0 ? (uint32_t)left : 0;
}

// True once dueMs is reached, safe across millis() wrap-around.
inline bool reached(uint32_t dueMs, uint32_t nowMs) { return (int32_t)(dueMs - nowMs) <= 0; }

} // namespace clocklogic

#endif
