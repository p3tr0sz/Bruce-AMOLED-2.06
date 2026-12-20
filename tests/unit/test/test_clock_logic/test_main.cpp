// Unit tests for the clock engine rules (src/modules/others/clock_logic.h).
// Run: ~/.platformio/penv/bin/pio test -e native
#include "modules/others/clock_logic.h"
#include <unity.h>

using clocklogic::Alarm;

namespace {

constexpr uint8_t SUN = 1 << 0, MON = 1 << 1, TUE = 1 << 2, WED = 1 << 3, THU = 1 << 4, FRI = 1 << 5,
                  SAT = 1 << 6;
constexpr uint8_t WEEKDAYS = MON | TUE | WED | THU | FRI;

struct tm at(int wday, int hour, int min, int sec = 0, int yday = 100) {
    struct tm t = {};
    t.tm_wday = wday;
    t.tm_hour = hour;
    t.tm_min = min;
    t.tm_sec = sec;
    t.tm_yday = yday;
    return t;
}

} // namespace

void setUp() {}
void tearDown() {}

// ---- secondsUntil ----
void test_disabled_never_rings() {
    TEST_ASSERT_EQUAL_INT32(-1, clocklogic::secondsUntil({7, 0, 0, false}, at(1, 6, 0)));
}

void test_once_later_today() {
    TEST_ASSERT_EQUAL_INT32(3600, clocklogic::secondsUntil({7, 0, 0, true}, at(1, 6, 0)));
}

void test_counts_seconds_of_current_minute() {
    TEST_ASSERT_EQUAL_INT32(3600 - 30, clocklogic::secondsUntil({7, 0, 0, true}, at(1, 6, 0, 30)));
}

void test_once_already_passed_means_tomorrow() {
    TEST_ASSERT_EQUAL_INT32(23 * 3600, clocklogic::secondsUntil({7, 0, 0, true}, at(1, 8, 0)));
}

void test_current_minute_counts_as_passed() {
    // 07:00:10 with a 07:00 alarm: the next ring is tomorrow, not now
    TEST_ASSERT_EQUAL_INT32(86400 - 10, clocklogic::secondsUntil({7, 0, 0, true}, at(1, 7, 0, 10)));
}

void test_weekdays_skip_weekend() {
    // Friday 08:00, weekday alarm at 07:00 -> Monday 07:00 (3 days minus 1 hour)
    TEST_ASSERT_EQUAL_INT32(3 * 86400 - 3600, clocklogic::secondsUntil({7, 0, WEEKDAYS, true}, at(5, 8, 0)));
}

void test_weekly_same_day_passed_is_seven_days() {
    // Wednesday-only alarm at 07:00, now Wednesday 08:00 -> next Wednesday
    TEST_ASSERT_EQUAL_INT32(7 * 86400 - 3600, clocklogic::secondsUntil({7, 0, WED, true}, at(3, 8, 0)));
}

void test_saturday_wraps_to_sunday() {
    TEST_ASSERT_EQUAL_INT32(86400 - 3600, clocklogic::secondsUntil({7, 0, SUN, true}, at(6, 8, 0)));
}

void test_midnight_alarm() {
    TEST_ASSERT_EQUAL_INT32(60, clocklogic::secondsUntil({0, 0, 0, true}, at(2, 23, 59)));
}

// ---- dueAt ----
void test_due_once_at_its_minute() {
    TEST_ASSERT_TRUE(clocklogic::dueAt({7, 30, 0, true}, at(4, 7, 30, 45)));
    TEST_ASSERT_FALSE(clocklogic::dueAt({7, 30, 0, true}, at(4, 7, 31)));
    TEST_ASSERT_FALSE(clocklogic::dueAt({7, 30, 0, true}, at(4, 8, 30)));
}

void test_due_respects_days() {
    TEST_ASSERT_TRUE(clocklogic::dueAt({7, 0, WEEKDAYS, true}, at(1, 7, 0)));
    TEST_ASSERT_FALSE(clocklogic::dueAt({7, 0, WEEKDAYS, true}, at(0, 7, 0)));
    TEST_ASSERT_FALSE(clocklogic::dueAt({7, 0, WEEKDAYS, true}, at(6, 7, 0)));
    TEST_ASSERT_TRUE(clocklogic::dueAt({7, 0, SAT, true}, at(6, 7, 0)));
}

void test_disabled_not_due() { TEST_ASSERT_FALSE(clocklogic::dueAt({7, 0, 0, false}, at(1, 7, 0))); }

// ---- minuteKey ----
void test_minute_key_changes_each_minute_and_day() {
    TEST_ASSERT_EQUAL_INT32(clocklogic::minuteKey(at(1, 7, 0, 0)), clocklogic::minuteKey(at(1, 7, 0, 59)));
    TEST_ASSERT_NOT_EQUAL(clocklogic::minuteKey(at(1, 7, 0)), clocklogic::minuteKey(at(1, 7, 1)));
    // same time of day on consecutive days differs
    TEST_ASSERT_NOT_EQUAL(clocklogic::minuteKey(at(1, 7, 0, 0, 10)), clocklogic::minuteKey(at(2, 7, 0, 0, 11)));
}

// ---- afterAlarmRing: auto snooze limit ----
void test_unanswered_resnoozes_three_times_then_stops() {
    uint8_t count = 0;
    TEST_ASSERT_TRUE(clocklogic::afterAlarmRing(-1, count));
    TEST_ASSERT_TRUE(clocklogic::afterAlarmRing(-1, count));
    TEST_ASSERT_TRUE(clocklogic::afterAlarmRing(-1, count));
    TEST_ASSERT_EQUAL_UINT8(3, count);
    TEST_ASSERT_FALSE(clocklogic::afterAlarmRing(-1, count));
    TEST_ASSERT_EQUAL_UINT8(0, count);
}

void test_tapping_snooze_resets_count() {
    uint8_t count = 2;
    TEST_ASSERT_TRUE(clocklogic::afterAlarmRing(0, count));
    TEST_ASSERT_EQUAL_UINT8(0, count);
    count = 3; // even when out of auto snoozes, a tap still snoozes
    TEST_ASSERT_TRUE(clocklogic::afterAlarmRing(0, count));
    TEST_ASSERT_EQUAL_UINT8(0, count);
}

void test_stop_never_snoozes() {
    uint8_t count = 1;
    TEST_ASSERT_FALSE(clocklogic::afterAlarmRing(1, count));
    TEST_ASSERT_EQUAL_UINT8(0, count);
}

void test_snooze_tap_between_timeouts_restarts_limit() {
    uint8_t count = 0;
    clocklogic::afterAlarmRing(-1, count);
    clocklogic::afterAlarmRing(-1, count);
    clocklogic::afterAlarmRing(0, count); // user taps snooze
    for (int i = 0; i < 3; i++) TEST_ASSERT_TRUE(clocklogic::afterAlarmRing(-1, count));
    TEST_ASSERT_FALSE(clocklogic::afterAlarmRing(-1, count));
}

// ---- millis() arithmetic ----
void test_ms_left_basic() {
    TEST_ASSERT_EQUAL_UINT32(500, clocklogic::msLeft(1500, 1000));
    TEST_ASSERT_EQUAL_UINT32(0, clocklogic::msLeft(1000, 1000));
    TEST_ASSERT_EQUAL_UINT32(0, clocklogic::msLeft(1000, 2000));
}

void test_ms_left_across_wrap() {
    const uint32_t now = 0xFFFFFF00u;
    const uint32_t end = now + 0x200u; // wraps past zero
    TEST_ASSERT_EQUAL_UINT32(0x200u, clocklogic::msLeft(end, now));
    TEST_ASSERT_EQUAL_UINT32(0, clocklogic::msLeft(end, end + 5));
}

void test_reached_across_wrap() {
    const uint32_t due = 0x00000010u; // set just before millis() wrapped
    TEST_ASSERT_FALSE(clocklogic::reached(due, 0xFFFFFFF0u));
    TEST_ASSERT_TRUE(clocklogic::reached(due, 0x00000010u));
    TEST_ASSERT_TRUE(clocklogic::reached(due, 0x00000100u));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_disabled_never_rings);
    RUN_TEST(test_once_later_today);
    RUN_TEST(test_counts_seconds_of_current_minute);
    RUN_TEST(test_once_already_passed_means_tomorrow);
    RUN_TEST(test_current_minute_counts_as_passed);
    RUN_TEST(test_weekdays_skip_weekend);
    RUN_TEST(test_weekly_same_day_passed_is_seven_days);
    RUN_TEST(test_saturday_wraps_to_sunday);
    RUN_TEST(test_midnight_alarm);
    RUN_TEST(test_due_once_at_its_minute);
    RUN_TEST(test_due_respects_days);
    RUN_TEST(test_disabled_not_due);
    RUN_TEST(test_minute_key_changes_each_minute_and_day);
    RUN_TEST(test_unanswered_resnoozes_three_times_then_stops);
    RUN_TEST(test_tapping_snooze_resets_count);
    RUN_TEST(test_stop_never_snoozes);
    RUN_TEST(test_snooze_tap_between_timeouts_restarts_limit);
    RUN_TEST(test_ms_left_basic);
    RUN_TEST(test_ms_left_across_wrap);
    RUN_TEST(test_reached_across_wrap);
    return UNITY_END();
}
