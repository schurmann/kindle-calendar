#include "telemetry.hpp"
#include "wifi_check.hpp"

#include <cassert>
#include <cstring>
#include <filesystem>
#include <unistd.h>

Activity activity;
DisplayDiagnostics display_diagnostics;

int main() {
    using namespace std::chrono_literals;
    SleepClock sleep{417398};
    assert(!sleep.advance(413102));
    assert(!sleep.advance(417398));
    assert(!sleep.advance(417399));
    auto elapsed = sleep.advance(427399);
    assert(elapsed == 10000);
    activity.resumed(elapsed, true);
    assert(!sleep.advance(423103));
    assert(!sleep.advance(427399));
    activity.resumed(sleep.advance(430399), false);
    assert(activity.asleep_ms == 13000 && activity.scheduled == 1 && activity.early == 1);

    const auto start = activity.started;
    std::istringstream routes(
        "Iface Destination Gateway Flags\n"
        "usb0 00000000 0100A8C0 0003\n"
        "wlan0 0001A8C0 00000000 0001\n"
        "wlan0 00000000 0101A8C0 0003\n");
    assert(wifi_gateway(routes) == "192.168.1.1");
    std::istringstream tcp(
        " 0: 00000000:0016 00000000:0000 0A\n"
        " 1: 5601A8C0:0016 DA01A8C0:A652 01\n");
    auto sockets = ssh_sockets(tcp, "192.168.1.86");
    assert(sockets.listening && sockets.established);
    std::istringstream loopback(" 0: 0100007F:0016 00000000:0000 0A\n");
    assert(!ssh_sockets(loopback, "192.168.1.86").listening);
    WifiLink link;
    assert(std::string(link.state()) == "disconnected");
    link.associated = true;
    assert(std::string(link.state()) == "no-address");
    std::strcpy(link.ip, "192.168.1.86");
    assert(std::string(link.state()) == "no-route");
    std::strcpy(link.gateway, "192.168.1.1");
    assert(std::string(link.state()) == "no-reply");
    link.reachable = true;
    assert(std::string(link.state()) == "connected");

    WifiRecovery recovery{start + 15s};
    using Action = WifiRecovery::Action;
    assert(recovery.decide(start, true, false) == Action::Finish);
    assert(recovery.decide(start + 14s, false, false) == Action::CheckAgain);
    assert(recovery.decide(start + 15s, false, true) == Action::CheckAgain);
    assert(recovery.decide(start + 16s, false, false) == Action::Reconnect);
    recovery.reconnected(start + 16s);
    assert(recovery.decide(start + 17s, false, false) == Action::CheckAgain);
    assert(recovery.decide(start + 32s, false, false) == Action::Finish);

    assert(activity.awake_ms(start + 2s) == 2000);
    activity.acquire_wifi(0, 0, start);
    activity.acquire_wifi(1, 1, start + 1s); // Diagnostics joined sync
    assert(activity.wifi_ms(start + 2s) == 2000);
    assert(!activity.confirm_restoration(0, 1, start + 3s));
    assert(!activity.confirm_restoration({}, 0, start + 4s));
    assert(activity.previous_wifi);
    assert(activity.confirm_restoration(0, 0, start + 5s));
    assert(!activity.previous_wifi);
    activity.acquire_wifi(1, 1, start + 10s);
    assert(activity.confirm_restoration(1, 1, start + 12s));
    assert(activity.wifi_ms(start + 60s) == 7000);

    activity.completed_sync(250ms, true);
    activity.completed_sync(350ms, false);
    activity.light = 5;
    display_diagnostics.full = 2;
    display_diagnostics.partial = 17;
    char dir[] = "/tmp/calendar-battery.XXXXXX";
    assert(mkdtemp(dir));
    std::string path = std::string(dir) + "/";
    std::ofstream(path + "capacity") << "16\n";
    std::ofstream(path + "charge_now") << "238\n";
    std::ofstream(path + "voltage_now") << "3714\n";
    std::ofstream(path + "current_now") << "-51\n";
    std::ofstream(path + "status") << "Discharging\n";
    const auto battery = read_battery(true, path);
    assert(battery.percent == 16 && battery.mah == 238 && battery.volts == 3.714 && battery.amps == -0.051);
    const auto json = telemetry_report(123, 2, battery);
    for (auto part : {R"("asleepMs":13000)", R"("wifiMs":7000)", R"("success":1,"failure":1,"syncMs":600)",
                      R"("full":2,"partial":17)", R"("light":5)", R"("state":"Discharging")", R"("amps":-0.051)"})
        assert(json.find(part) != std::string::npos);
    std::ofstream(path + "capacity") << "101";
    std::ofstream(path + "current_now") << "0bad";
    std::ofstream(path + "status") << "unknown";
    std::filesystem::remove(path + "voltage_now");
    const auto invalid = read_battery(true, path);
    assert(!invalid.percent && !invalid.amps && invalid.status.empty() && !invalid.volts);
    assert(telemetry_report(123, 3, invalid).find("amps") == std::string::npos);
    std::filesystem::remove_all(path);
}
