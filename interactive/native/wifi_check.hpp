#pragma once

#include <arpa/inet.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <fstream>
#include <string>

struct WifiLink {
    char ip[INET_ADDRSTRLEN]{};
    char gateway[INET_ADDRSTRLEN]{};
    bool associated = false;
    bool listening = false;
    bool reachable = false;

    const char *state() const {
        if (!associated) return "disconnected";
        if (!ip[0]) return "no-address";
        if (!gateway[0]) return "no-route";
        return reachable ? "connected" : "no-reply";
    }
};

inline std::string wifi_gateway(std::istream &routes) {
    std::string line;
    while (std::getline(routes, line)) {
        char iface[IFNAMSIZ]{};
        unsigned dest, gateway, flags;
        if (std::sscanf(line.c_str(), "%15s %x %x %x", iface, &dest, &gateway, &flags) != 4 ||
            std::string(iface) != "wlan0" || dest || !gateway || (flags & 3) != 3) continue;
        char address[INET_ADDRSTRLEN]{};
        if (inet_ntop(AF_INET, &gateway, address, sizeof(address))) return address;
    }
    return {};
}

struct SshSockets {
    bool listening = false;
    bool established = false;
};

inline SshSockets ssh_sockets(std::istream &tcp, const char *ip) {
    SshSockets result;
    std::string line;
    while (std::getline(tcp, line)) {
        unsigned local, port, state;
        if (std::sscanf(line.c_str(), " %*d: %x:%x %*s %x", &local, &port, &state) != 3 || port != 22)
            continue;
        if (state == 1) result.established = true;
        if (state == 10 && (!local || local == inet_addr(ip))) result.listening = true;
    }
    return result;
}

inline WifiLink wifi_link(bool associated) {
    WifiLink link;
    link.associated = associated;
    if (!associated) return link;
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return link;
    ifreq request{};
    std::snprintf(request.ifr_name, sizeof(request.ifr_name), "wlan0");
    if (ioctl(fd, SIOCGIFADDR, &request) == 0) {
        const auto addr = reinterpret_cast<sockaddr_in *>(&request.ifr_addr);
        if (addr->sin_addr.s_addr) inet_ntop(AF_INET, &addr->sin_addr, link.ip, sizeof(link.ip));
    }
    close(fd);
    if (link.ip[0]) {
        std::ifstream routes("/proc/net/route"), tcp("/proc/net/tcp");
        std::snprintf(link.gateway, sizeof(link.gateway), "%s", wifi_gateway(routes).c_str());
        link.listening = ssh_sockets(tcp, link.ip).listening;
    }
    return link;
}

constexpr auto wifi_connect_timeout = std::chrono::seconds(15);

// Only an explicit Diagnostics session may cycle the radio. Keep the
// original lease (and its deadline) through the single recovery attempt.
struct WifiRecovery {
    using Clock = std::chrono::steady_clock;
    Clock::time_point deadline{};
    bool retried = false;

    enum class Action { Finish, CheckAgain, Reconnect };
    Action decide(Clock::time_point now, bool connected, bool busy) const {
        if (connected) return Action::Finish;
        if (now < deadline || (busy && !retried)) return Action::CheckAgain;
        if (retried) return Action::Finish;
        return Action::Reconnect;
    }

    void reconnected(Clock::time_point now) {
        retried = true;
        deadline = now + wifi_connect_timeout;
    }
};
