#pragma once

#include <fstream>
#include <optional>
#include <string>

struct Battery {
    std::optional<int> percent, mah;
    std::optional<double> volts, amps;
    std::string status;
};

// Lab126's MAX77696 exports mAh, mV and signed mA, unlike generic Linux
// power supplies. Never infer units from magnitude (especially near zero).
inline Battery read_battery(bool electrical,
    const std::string &root = "/sys/class/power_supply/max77696-battery/") {
    auto number = [&](const char *name, int min, int max) -> std::optional<int> {
        std::ifstream file(root + name);
        int n;
        char extra;
        if (!(file >> n) || n < min || n > max || file >> extra) return {};
        return n;
    };
    Battery b;
    b.percent = number("capacity", 0, 100);
    std::ifstream status(root + "status");
    std::string state;
    std::getline(status, state);
    if (state == "Charging" || state == "Discharging" || state == "Full" || state == "Not charging")
        b.status = state;
    if (electrical) {
        b.mah = number("charge_now", 0, 10000);
        if (auto mv = number("voltage_now", 2000, 5000)) b.volts = *mv / 1000.0;
        if (auto ma = number("current_now", -5000, 5000)) b.amps = *ma / 1000.0;
    }
    return b;
}
