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
};

bool remote_enabled();
SyncDiagnostics sync_diagnostics();
std::optional<std::string> read_cache();
bool save_cache(const char *data);
void start_sync();
bool request_sync();
enum class SyncAccess { Wait, CalendarOnly, Connected };
void service_sync(bool (*deliver)(const std::optional<std::string> &), SyncAccess access);
bool sync_in_flight();
int sync_wait_ms();
void sync_resumed(std::chrono::milliseconds asleep);
void stop_sync();
