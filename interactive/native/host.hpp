#pragma once

#include <lvgl.h>
#include <ctime>

constexpr int width = 1072;
constexpr int height = 1448;

struct DisplayDiagnostics {
    unsigned full = 0, partial = 0;
    std::time_t last_refresh = 0, last_wake = 0;
    const char *reason = "";
    unsigned left = 0, top = 0, width = 0, height = 0, changed_writes = 0;
};

extern DisplayDiagnostics display_diagnostics;

void start_app(const char *script);
void stop_app();
void service_app();
bool app_uses_discrete_swipes();
void app_swipe(int x, int y);
int app_wait_ms();

void request_quit();
