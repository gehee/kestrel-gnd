#include <cstdio>
#include "platform/battery_alarm.hpp"

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static void test_debounce_and_repeats() {
    platform::BatteryAlarm a;
    const uint64_t t0 = 10'000'000;

    // Healthy reading stays silent.
    CHECK(a.update(0, t0) == 0);
    CHECK(a.update(0, t0 + 5'000'000) == 0);

    // Warning must persist continuously for 3 s before triggering.
    CHECK(a.update(1, t0 + 6'000'000) == 0);
    CHECK(a.update(1, t0 + 8'999'999) == 0);
    // Transient recovery resets pending debounce.
    CHECK(a.update(0, t0 + 8'999'999) == 0);
    CHECK(a.update(1, t0 + 9'000'000) == 0);
    CHECK(a.update(1, t0 + 11'999'999) == 0);
    CHECK(a.update(1, t0 + 12'000'000) == 1);

    // Warning repeats every 10 s while condition holds.
    CHECK(a.update(1, t0 + 21'999'999) == 0);
    CHECK(a.update(1, t0 + 22'000'000) == 1);

    // Escalation 1 -> 2 also waits 3 s before triggering critical.
    CHECK(a.update(2, t0 + 23'000'000) == 0);
    CHECK(a.update(2, t0 + 25'999'999) == 0);
    CHECK(a.update(2, t0 + 26'000'000) == 2);

    // Critical repeats every 3 s.
    CHECK(a.update(2, t0 + 28'999'999) == 0);
    CHECK(a.update(2, t0 + 29'000'000) == 2);

    // Recovery for 3 s returns to confirmed 0; missing data (< 0) resets immediately.
    CHECK(a.update(0, t0 + 30'000'000) == 0);
    CHECK(a.update(0, t0 + 33'000'000) == 0);
    CHECK(a.update(1, t0 + 34'000'000) == 0);
    CHECK(a.update(-1, t0 + 35'000'000) == 0);
    CHECK(a.update(2, t0 + 36'000'000) == 0);
    CHECK(a.update(2, t0 + 38'999'999) == 0);
    CHECK(a.update(2, t0 + 39'000'000) == 2);
}

int main() {
    test_debounce_and_repeats();
    std::printf(fails ? "battery_alarm_test: %d FAILED\n" : "battery_alarm_test: all passed\n", fails);
    return fails ? 1 : 0;
}
