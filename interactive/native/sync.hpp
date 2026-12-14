#pragma once

#include <optional>
#include <string>
#include <ctime>
#include <chrono>

struct SyncDiagnostics {
    std::time_t last_attempt;
    int next_seconds;
    bool in_flight;
    std::string error;
    const char *telemetry;
};

bool remote_enabled();
SyncDiagnostics sync_diagnostics();
std::optional<std::string> read_cache();
bool save_cache(const char *data);
void start_sync();
bool request_sync();
void service_sync(bool (*deliver)(const std::optional<std::string> &), bool can_start);
bool sync_in_flight();
int sync_wait_ms();
void sync_resumed(std::chrono::milliseconds asleep);
void stop_sync();
