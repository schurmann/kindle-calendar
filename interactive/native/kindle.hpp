#pragma once

#include <csignal>
#include <cstdint>

struct Region {
    int left = width, top = height, right = -1, bottom = -1;

    unsigned changed_writes = 0;

    bool empty() const { return right < left; }
    void include(int x, int y);
};

void run_kindle(const uint8_t *surface, Region &dirty, volatile std::sig_atomic_t &stopping,
    void (*touch)(int, int, bool), int (*process_ui)(), int idle_seconds, bool probe);
int kindle_idle_seconds();
