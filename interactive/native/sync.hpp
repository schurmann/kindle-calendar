#pragma once

#include <optional>
#include <string>
#include <ctime>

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
void service_sync(void (*deliver)(const std::optional<std::string> &));
int sync_wait_ms();
void stop_sync();
