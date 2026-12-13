#pragma once

#include <chrono>
#include <cstdint>
#include <optional>

// A PW3 boot clock can jump backwards by ~4.3 s while awake. Its
// recovery must never reset input, trigger a refresh or count as a wake.
struct SleepClock {
    int64_t high_water;

    int64_t advance(int64_t suspended_ms) {
        if (suspended_ms <= high_water) return 0;
        const auto elapsed = suspended_ms - high_water;
        high_water = suspended_ms;
        return elapsed > 150 ? elapsed : 0;
    }
};

struct Activity {
    using Clock = std::chrono::steady_clock;
    using Time = Clock::time_point;
    using Ms = std::chrono::milliseconds;

    Time started = Clock::now();
    int64_t awake_ms(Time now) const { return std::chrono::duration_cast<Ms>(now - started).count(); }

    int64_t asleep_ms = 0;
    unsigned scheduled = 0, early = 0;
    void resumed(int64_t ms, bool alarm) {
        asleep_ms += ms;
        ++(alarm ? scheduled : early);
    }

    // Keep ownership and timing together. Diagnostics and sync share the
    // original settings even if the first restoration attempt fails.
    struct WifiSettings { int wireless, wifi; Time acquired; };
    std::optional<WifiSettings> previous_wifi;
    Clock::duration wifi_elapsed{};
    void acquire_wifi(int wireless, int wifi, Time now) {
        if (!previous_wifi) previous_wifi = {wireless, wifi, now};
    }
    bool confirm_restoration(std::optional<int> wireless, std::optional<int> wifi, Time now) {
        if (!previous_wifi) return true;
        if (wireless != previous_wifi->wireless || wifi != previous_wifi->wifi) return false;
        wifi_elapsed += now - previous_wifi->acquired;
        previous_wifi.reset();
        return true;
    }
    int64_t wifi_ms(Time now) const {
        return std::chrono::duration_cast<Ms>(wifi_elapsed +
            (previous_wifi ? now - previous_wifi->acquired : Clock::duration::zero())).count();
    }

    unsigned success = 0, failure = 0;
    Clock::duration sync_elapsed{};
    void completed_sync(Clock::duration elapsed, bool accepted) {
        sync_elapsed += elapsed;
        ++(accepted ? success : failure);
    }
    std::optional<int> light;
};
