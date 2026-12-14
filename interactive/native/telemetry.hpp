#pragma once

#include "battery.hpp"
#include "host.hpp"

#include <sstream>

inline std::string telemetry_report(int64_t run, int64_t sequence, const Battery &battery) {
    std::ostringstream json;
    auto now = Activity::Clock::now();
    json << R"({"v":1,"run":)" << run << R"(,"seq":)" << sequence
         << R"(,"awakeMs":)" << activity.awake_ms(now)
         << R"(,"asleepMs":)" << activity.asleep_ms
         << R"(,"scheduled":)" << activity.scheduled << R"(,"early":)" << activity.early
         << R"(,"wifiMs":)" << activity.wifi_ms(now)
         << R"(,"success":)" << activity.success << R"(,"failure":)" << activity.failure
         << R"(,"syncMs":)" << std::chrono::duration_cast<Activity::Ms>(activity.sync_elapsed).count()
         << R"(,"full":)" << display_diagnostics.full << R"(,"partial":)" << display_diagnostics.partial;
    if (activity.light && *activity.light <= 255) json << R"(,"light":)" << *activity.light;
    if (battery.percent) json << R"(,"percent":)" << *battery.percent;
    if (battery.mah) json << R"(,"mah":)" << *battery.mah;
    if (battery.volts) json << R"(,"volts":)" << *battery.volts;
    if (battery.amps) json << R"(,"amps":)" << *battery.amps;
    if (!battery.status.empty()) json << R"(,"state":")" << battery.status << '"';
    json << '}';
    return json ? json.str() : std::string{};
}
