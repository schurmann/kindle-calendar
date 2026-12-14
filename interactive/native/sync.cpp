#include "sync.hpp"
#include "telemetry.hpp"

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
#include <stdexcept>
#include <string_view>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace {
using Clock = std::chrono::steady_clock;
using WallClock = std::chrono::system_clock;
constexpr size_t max_snapshot = 4 * 1024 * 1024;
Clock::time_point next;
bool manual_request = false;
pid_t child = -1;
Clock::time_point fetch_started;
int outcome_fd = -1;
const char *telemetry_status = "Off";
int64_t run_ms = 0, sequence = 0;
int output = -1;
const char *url;
const char *cache_path;
std::string default_cache;
int interval_seconds = 900;
std::time_t last_attempt = 0;
std::string last_error;

struct QuietHours {
    int start, end;
    std::time_t cached_start = 0, cached_end = 0;

    bool contains(int minute) const {
        return start < end ? minute >= start && minute < end : minute >= start || minute < end;
    }

    std::time_t next_allowed(std::time_t at) {
        if (at >= cached_start && at < cached_end) return cached_end;
        std::tm local{};
        if (!localtime_r(&at, &local) || !contains(local.tm_hour * 60 + local.tm_min)) return at;
        // Walk actual minutes so skipped and repeated local hours follow the configured time zone.
        auto boundary = at - local.tm_sec + 60;
        while (localtime_r(&boundary, &local) && contains(local.tm_hour * 60 + local.tm_min))
            boundary += 60;
        cached_start = at;
        cached_end = boundary;
        return boundary;
    }
};

std::optional<QuietHours> quiet_hours;

int parse_minute(std::string_view time) {
    if (time.size() != 5 || time[2] != ':') return -1;
    for (char digit : {time[0], time[1], time[3], time[4]})
        if (digit < '0' || digit > '9') return -1;
    const int hours = (time[0] - '0') * 10 + time[1] - '0';
    const int minutes = (time[3] - '0') * 10 + time[4] - '0';
    return hours < 24 && minutes < 60 ? hours * 60 + minutes : -1;
}

void read_quiet_hours() {
    const char *setting = std::getenv("CALENDAR_SYNC_QUIET_HOURS");
    if (!setting || !*setting) return;
    const std::string_view range(setting);
    if (range.size() == 11 && range[5] == '-') {
        const int start = parse_minute(range.substr(0, 5));
        const int end = parse_minute(range.substr(6));
        if (start >= 0 && end >= 0 && start != end) {
            quiet_hours = QuietHours{start, end};
            return;
        }
    }
    throw std::invalid_argument("CALENDAR_SYNC_QUIET_HOURS must be HH:MM-HH:MM with different times");
}

Clock::time_point next_attempt(Clock::time_point now) {
    if (!quiet_hours || manual_request) return next;
    const auto wall = WallClock::now();
    const auto scheduled = wall + std::max(next - now, Clock::duration::zero());
    const auto second = std::chrono::floor<std::chrono::seconds>(scheduled);
    const auto allowed = quiet_hours->next_allowed(WallClock::to_time_t(second));
    if (allowed == WallClock::to_time_t(second)) return next;
    return now + std::chrono::duration_cast<Clock::duration>(WallClock::from_time_t(allowed) - wall);
}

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

std::vector<const char *> curl_arguments(bool post) {
    std::vector<const char *> args{
        "curl", "-q", "--fail", "--silent", "--max-time", "20",
        "--connect-timeout", "6", "--max-filesize", "4194304", "--proto", "=https,http", "--globoff"
    };
    if (const char *netrc = std::getenv("CALENDAR_NETRC"))
        args.insert(args.end(), {"--netrc-file", netrc});
    if (post) args.insert(args.end(), {
        "--header", "Content-Type: application/json", "--data-binary", "@-",
        "--write-out", "%{stderr}%header{x-calendar-telemetry}"
    });
    args.insert(args.end(), {"--", url, nullptr});
    return args;
}

void configure_telemetry() {
    const auto enabled = std::getenv("CALENDAR_TELEMETRY");
    if (!enabled || std::strcmp(enabled, "1") || !remote_enabled()) return;
    telemetry_status = "Skipped";
    // Only send reports to the canonical URL, without userinfo, query or fragment.
    const std::string_view api(url);
    const auto prefix = api.substr(0, 8) == "https://" ? 8 : api.substr(0, 7) == "http://" ? 7 : 0;
    if (!prefix) return;
    const auto path = api.find_first_of("/?#@", prefix);
    if (path == std::string_view::npos || path == prefix || api.substr(path) != "/api/v1/calendar") return;
    run_ms = std::chrono::duration_cast<std::chrono::milliseconds>(WallClock::now().time_since_epoch()).count();
    if (run_ms > 0) telemetry_status = "Pending";
}

std::string make_report() {
    try {
        Battery battery;
#ifdef CALENDAR_KINDLE
        battery = read_battery(true);
#endif
        return telemetry_report(run_ms, sequence, battery);
    } catch (...) {
        return {};
    }
}

// Keep the report out of argv and the snapshot file. A bounded report fits in
// an empty Linux pipe before curl starts reading its stdin.
bool report_input(const std::string &body) {
    int input[2];
    if (body.empty() || body.size() > 1024 || pipe(input) != 0) return false;
    const bool ready = write(input[1], body.data(), body.size()) == static_cast<ssize_t>(body.size())
        && dup2(input[0], STDIN_FILENO) >= 0;
    close(input[0]);
    close(input[1]);
    return ready;
}

void finish_telemetry() {
    if (outcome_fd < 0) return;
    char buffer[32];
    const auto count = read(outcome_fd, buffer, sizeof(buffer));
    close(outcome_fd);
    outcome_fd = -1;
    const std::string_view outcome(buffer, count > 0 ? count : 0);
    // Never pass arbitrary response headers or curl diagnostics to the UI.
    telemetry_status = "Unconfirmed";
    for (const char *known : {"accepted", "ignored", "disabled", "invalid", "regression",
                              "too-large", "unsupported-type", "storage-error", "Skipped"})
        if (outcome == known) telemetry_status = known;
}

bool fetch() {
    if (run_ms > 0) telemetry_status = "Skipped";
    const char *temporary_dir = std::getenv("TMPDIR");
    std::string path = std::string(temporary_dir ? temporary_dir : "/tmp") + "/kindle-calendar.XXXXXX";
    output = mkstemp(&path[0]);
    if (output < 0) return false;
    unlink(path.c_str());
    fcntl(output, F_SETFD, FD_CLOEXEC);
    // A separate nonblocking channel keeps curl's write-out away from the
    // snapshot, even for an HTTP error or a maliciously long outcome header.
    int result[2] = {-1, -1};
    const bool report = run_ms > 0 && pipe2(result, O_CLOEXEC | O_NONBLOCK) == 0;
    if (report) ++sequence;
    const auto get = curl_arguments(false);
    const auto post = curl_arguments(true);
#ifndef CALENDAR_KINDLE
    // SDL can have other threads. Finish allocations before forking there.
    const auto body = report ? make_report() : std::string{};
#endif
    child = fork();
    if (child == 0) {
        if (dup2(output, STDOUT_FILENO) < 0) _exit(127);
        bool send = false;
        if (report && dup2(result[1], STDERR_FILENO) >= 0) {
#ifdef CALENDAR_KINDLE
            // The Kindle is single-threaded. Read sysfs only in this child.
            const auto body = make_report();
#endif
            send = report_input(body);
            if (!send) (void)write(STDERR_FILENO, "Skipped", 7);
        }
        execvp("curl", const_cast<char **>((send ? post : get).data()));
        _exit(127);
    }
    if (report) {
        close(result[1]);
        if (child > 0) {
            outcome_fd = result[0];
            telemetry_status = "Sending";
        } else close(result[0]);
    }
    if (child > 0) return true;
    close(output);
    output = -1;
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
    read_quiet_hours();
    configure_telemetry();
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
    if (child <= 0) {
        manual_request = true;
        next = Clock::now();
    }
    return true;
}

void service_sync(bool (*deliver)(const std::optional<std::string> &), bool can_start) {
    if (!remote_enabled()) return;
    if (child > 0) {
        int status = 0;
        pid_t completed = waitpid(child, &status, WNOHANG);
        if (completed == 0 || (completed < 0 && errno == EINTR)) return;
        finish_telemetry();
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
        const bool accepted = deliver(snapshot);
        activity.completed_sync(Clock::now() - fetch_started, accepted);
    }
    const auto now = Clock::now();
    if (can_start && now >= next_attempt(now)) {
        manual_request = false;
        last_attempt = std::time(nullptr);
        fetch_started = now;
        if (!fetch()) {
            last_error = "Could not start the request";
            next = Clock::now() + std::chrono::seconds(interval_seconds);
            deliver(std::nullopt);
            activity.completed_sync(Clock::now() - fetch_started, false);
        }
    }
}

SyncDiagnostics sync_diagnostics() {
    const auto now = Clock::now();
    const auto remaining = std::chrono::ceil<std::chrono::seconds>(next_attempt(now) - now).count();
    return {last_attempt, remote_enabled() && child <= 0 ? static_cast<int>(std::max<int64_t>(0, remaining)) : -1,
        child > 0, last_error, telemetry_status};
}

int sync_wait_ms() {
    if (!remote_enabled()) return -1;
    if (child > 0) return 250;
    const auto now = Clock::now();
    return std::max<int64_t>(0, std::chrono::ceil<std::chrono::milliseconds>(next_attempt(now) - now).count());
}

bool sync_in_flight() { return child > 0; }

void sync_resumed(std::chrono::milliseconds asleep) { next -= asleep; }

void stop_sync() {
    if (child <= 0) return;
    kill(child, SIGKILL);
    while (waitpid(child, nullptr, 0) < 0 && errno == EINTR) {}
    finish_telemetry();
    close(output);
    output = -1;
    child = -1;
}
