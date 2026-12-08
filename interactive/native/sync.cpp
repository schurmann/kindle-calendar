#include "sync.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <signal.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

extern char **environ;

namespace {
using Clock = std::chrono::steady_clock;
constexpr size_t max_snapshot = 4 * 1024 * 1024;
Clock::time_point next;
pid_t child = -1;
int output = -1;
const char *url;
const char *cache_path;
std::string default_cache;
int interval_seconds = 900;
std::time_t last_attempt = 0;
std::string last_error;

std::optional<std::string> read_snapshot(int fd) {
    std::string result;
    std::array<char, 8192> block;
    while (true) {
        ssize_t size = read(fd, block.data(), block.size());
        if (size < 0 && errno == EINTR) continue;
        if (size < 0 || result.size() + size > max_snapshot) return std::nullopt;
        if (size == 0) return result;
        result.append(block.data(), size);
    }
}

bool fetch() {
    const char *temporary_dir = std::getenv("TMPDIR");
    std::string path = std::string(temporary_dir ? temporary_dir : "/tmp") + "/kindle-calendar.XXXXXX";
    output = mkstemp(&path[0]);
    if (output < 0) return false;
    unlink(path.c_str());
    fcntl(output, F_SETFD, FD_CLOEXEC);
    posix_spawn_file_actions_t actions;
    int error = posix_spawn_file_actions_init(&actions);
    if (!error) {
        error = posix_spawn_file_actions_adddup2(&actions, output, STDOUT_FILENO);
        std::vector<const char *> args{
            "curl", "-q", "--fail", "--silent", "--show-error", "--max-time", "20",
            "--connect-timeout", "6", "--max-filesize", "4194304", "--proto", "=https,http", "--globoff"
        };
        if (const char *netrc = std::getenv("CALENDAR_NETRC")) {
            args.push_back("--netrc-file");
            args.push_back(netrc);
        }
        args.insert(args.end(), {"--", url, nullptr});
        if (!error) error = posix_spawnp(&child, "curl", &actions, nullptr,
            const_cast<char **>(args.data()), environ);
        posix_spawn_file_actions_destroy(&actions);
    }
    if (!error) return true;
    child = -1;
    close(output);
    output = -1;
    std::fprintf(stderr, "cannot start calendar synchronization: %s\n", std::strerror(error));
    return false;
}
}

void start_sync() {
    url = std::getenv("CALENDAR_API_URL");
    cache_path = std::getenv("CALENDAR_CACHE");
    if (remote_enabled() && !cache_path) {
        const char *root = std::getenv("XDG_CACHE_HOME");
        const char *home = std::getenv("HOME");
        auto directory = root && *root ? std::filesystem::path(root)
            : home && *home ? std::filesystem::path(home) / ".cache" : std::filesystem::path();
        if (!directory.empty()) {
            directory /= "kindle-calendar";
            std::error_code error;
            std::filesystem::create_directories(directory, error);
            if (!error) {
                default_cache = directory / "snapshot.json";
                cache_path = default_cache.c_str();
            }
        }
    }
    const char *interval = std::getenv("CALENDAR_SYNC_SECONDS");
    if (interval) interval_seconds = std::clamp(std::atoi(interval), 1, 86400);
    next = Clock::now();
}

bool remote_enabled() { return url && *url; }

std::optional<std::string> read_cache() {
    if (!cache_path || !*cache_path) return std::nullopt;
    int fd = open(cache_path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return std::nullopt;
    struct stat status{};
    auto data = fstat(fd, &status) == 0 && S_ISREG(status.st_mode) ? read_snapshot(fd) : std::nullopt;
    close(fd);
    return data;
}

bool save_cache(const char *data) {
    if (!cache_path || !*cache_path) return false;
    size_t remaining = std::strlen(data);
    if (remaining > max_snapshot) return false;
    std::string temp = std::string(cache_path) + ".XXXXXX";
    int fd = mkstemp(&temp[0]);
    if (fd < 0) return false;
    while (remaining) {
        ssize_t count = write(fd, data, remaining);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) break;
        data += count;
        remaining -= count;
    }
    bool written = remaining == 0 && fsync(fd) == 0;
    int closed = close(fd);
    if (written && closed == 0 && rename(temp.c_str(), cache_path) == 0) {
        std::string directory(cache_path);
        const auto slash = directory.find_last_of('/');
        directory = slash == std::string::npos ? "." : slash == 0 ? "/" : directory.substr(0, slash);
        int parent = open(directory.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (parent >= 0) {
            fsync(parent);
            close(parent);
        }
        return true;
    }
    unlink(temp.c_str());
    return false;
}

bool request_sync() {
    if (!remote_enabled()) return false;
    if (child <= 0) next = Clock::now();
    return true;
}

void service_sync(void (*deliver)(const std::optional<std::string> &)) {
    if (!remote_enabled()) return;
    if (child > 0) {
        int status = 0;
        pid_t completed = waitpid(child, &status, WNOHANG);
        if (completed == 0 || (completed < 0 && errno == EINTR)) return;
        std::optional<std::string> snapshot;
        if (completed > 0 && WIFEXITED(status) && WEXITSTATUS(status) == 0
            && lseek(output, 0, SEEK_SET) == 0) snapshot = read_snapshot(output);
        if (snapshot) last_error.clear();
        else if (completed > 0 && WIFEXITED(status) && WEXITSTATUS(status) != 0)
            last_error = "curl exit " + std::to_string(WEXITSTATUS(status));
        else last_error = "Could not read the response";
        close(output);
        output = -1;
        child = -1;
        next = Clock::now() + std::chrono::seconds(interval_seconds);
        deliver(snapshot);
    }
    if (Clock::now() >= next) {
        last_attempt = std::time(nullptr);
        if (!fetch()) {
            last_error = "Could not start the request";
            next = Clock::now() + std::chrono::seconds(interval_seconds);
            deliver(std::nullopt);
        }
    }
}

SyncDiagnostics sync_diagnostics() {
    const auto remaining = std::chrono::ceil<std::chrono::seconds>(next - Clock::now()).count();
    return {last_attempt, remote_enabled() && child <= 0 ? static_cast<int>(std::max<int64_t>(0, remaining)) : -1,
        child > 0, last_error};
}

int sync_wait_ms() {
    if (!remote_enabled()) return -1;
    if (child > 0) return 250;
    return std::max<int64_t>(0, std::chrono::duration_cast<std::chrono::milliseconds>(next - Clock::now()).count());
}

void stop_sync() {
    if (child <= 0) return;
    kill(child, SIGKILL);
    while (waitpid(child, nullptr, 0) < 0 && errno == EINTR) {}
    close(output);
    output = -1;
    child = -1;
}
