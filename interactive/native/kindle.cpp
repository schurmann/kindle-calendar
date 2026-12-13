#include "host.hpp"
#include "kindle.hpp"

#include <fbink.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <fstream>
#include <glob.h>
#include <iostream>
#include <linux/input.h>
#include <linux/fb.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <stdexcept>
#include <string>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

extern char **environ;

namespace {
using Clock = std::chrono::steady_clock;
int config(const char *name, int fallback, int low, int high) {
    const char *value = std::getenv(name);
    if (!value) return fallback;
    int parsed = std::stoi(value);
    if (parsed < low || parsed > high) throw std::runtime_error(std::string("invalid ") + name);
    return parsed;
}

WFM_MODE_INDEX_T waveform(const char *name, WFM_MODE_INDEX_T fallback) {
    const char *value = std::getenv(name);
    if (!value) return fallback;
    if (std::strcmp(value, "AUTO") == 0) return WFM_AUTO;
    if (std::strcmp(value, "GC16") == 0) return WFM_GC16;
    if (std::strcmp(value, "GL16") == 0) return WFM_GL16;
    if (std::strcmp(value, "DU") == 0) return WFM_DU;
    throw std::runtime_error(std::string("invalid waveform in ") + name);
}

void check(int result, const char *message) {
    if (result < 0) throw std::runtime_error(std::string(message) + ": " + std::strerror(-result));
}

template <size_t N>
bool bit(const std::array<unsigned char, N> &bits, unsigned value) {
    return bits[value / 8] & (1u << (value % 8));
}

struct Touchscreen {
    int fd = -1;
    bool multitouch = false;
    bool protocol_b = false;
    input_absinfo x_range{}, y_range{};
    int rotation = config("CALENDAR_TOUCH_ROTATION", 0, 0, 270);
    int slot = 0, x = 0, y = 0;
    bool down = false, delivered_down = false, have_x = false, have_y = false, dropped = false;

    bool open_device(const char *path) {
        int candidate = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (candidate < 0) return false;
        std::array<unsigned char, ABS_MAX / 8 + 1> axes{};
        std::array<unsigned char, KEY_MAX / 8 + 1> keys{};
        std::array<unsigned char, INPUT_PROP_MAX / 8 + 1> props{};
        ioctl(candidate, EVIOCGBIT(EV_ABS, axes.size()), axes.data());
        ioctl(candidate, EVIOCGBIT(EV_KEY, keys.size()), keys.data());
        ioctl(candidate, EVIOCGPROP(props.size()), props.data());
        const bool direct = bit(props, INPUT_PROP_DIRECT);
        const bool single = bit(axes, ABS_X) && bit(axes, ABS_Y) && bit(keys, BTN_TOUCH);
        const bool multi = bit(axes, ABS_MT_POSITION_X) && bit(axes, ABS_MT_POSITION_Y)
            && (bit(axes, ABS_MT_TRACKING_ID) || bit(keys, BTN_TOUCH));
        const bool has_slots = bit(axes, ABS_MT_SLOT);
        const bool use_multi = multi && !single;
        // Legacy Linux headers do not parenthesize the EVIOCGABS argument.
        const int x_axis = use_multi ? ABS_MT_POSITION_X : ABS_X;
        const int y_axis = use_multi ? ABS_MT_POSITION_Y : ABS_Y;
        if ((!multi && !single) || (!direct && !bit(keys, BTN_TOUCH) && !std::getenv("CALENDAR_TOUCH_DEVICE"))
            || ioctl(candidate, EVIOCGABS(x_axis), &x_range) < 0
            || ioctl(candidate, EVIOCGABS(y_axis), &y_range) < 0
            || x_range.minimum >= x_range.maximum || y_range.minimum >= y_range.maximum) {
            close(candidate);
            return false;
        }
        fd = candidate;
        multitouch = use_multi;
        protocol_b = use_multi && has_slots;
        std::cerr << "touch " << path << " axes " << x_range.minimum << ".." << x_range.maximum
                  << ' ' << y_range.minimum << ".." << y_range.maximum << " rotation " << rotation
                  << " mode " << (protocol_b ? "MT-B" : multitouch ? "MT-A" : "single") << '\n';
        return true;
    }

    void detect() {
        if (rotation % 90) throw std::runtime_error("touch rotation must be a multiple of 90");
        if (const char *path = std::getenv("CALENDAR_TOUCH_DEVICE")) {
            if (!open_device(path)) throw std::runtime_error("configured device lacks usable touch axes");
            return;
        }
        glob_t paths{};
        if (glob("/dev/input/event*", 0, nullptr, &paths) == 0) {
            for (size_t i = 0; i < paths.gl_pathc && fd < 0; ++i) open_device(paths.gl_pathv[i]);
        }
        globfree(&paths);
        if (fd < 0) throw std::runtime_error("no touchscreen found; inspect evdev capabilities");
    }

    ~Touchscreen() { if (fd >= 0) close(fd); }

    void reset(void (*touch)(int, int, bool)) {
        down = delivered_down = have_x = have_y = false;
        slot = 0;
        touch(-1, -1, false);
    }

    void publish(void (*touch)(int, int, bool)) {
        if (!have_x || !have_y || (!down && !delivered_down)) return;
        auto fraction = [](int v, const input_absinfo &r) {
            return std::clamp((v - static_cast<double>(r.minimum)) / (r.maximum - static_cast<double>(r.minimum)), 0.0, 1.0);
        };
        double u = fraction(x, x_range), v = fraction(y, y_range);
        switch (rotation) {
            case 90: std::swap(u, v); u = 1 - u; break;
            case 180: u = 1 - u; v = 1 - v; break;
            case 270: std::swap(u, v); v = 1 - v; break;
        }
        touch(u * (width - 1) + 0.5, v * (height - 1) + 0.5, down);
        delivered_down = down;
    }

    void event(const input_event &event, void (*touch)(int, int, bool)) {
        if (event.type == EV_SYN && event.code == SYN_DROPPED) {
            dropped = true;
            reset(touch);
            return;
        }
        if (event.type == EV_SYN && event.code == SYN_REPORT) {
            if (!dropped) publish(touch);
            else if (protocol_b) {
                input_absinfo current{};
                if (ioctl(fd, EVIOCGABS(ABS_MT_SLOT), &current) == 0) slot = current.value;
            }
            dropped = false;
            if (multitouch && !protocol_b) slot = 0;
            return;
        }
        if (dropped) return;
        if (event.type == EV_SYN && event.code == SYN_MT_REPORT && multitouch && !protocol_b) {
            ++slot;
        } else if (event.type == EV_KEY && event.code == BTN_TOUCH && !protocol_b) {
            down = event.value != 0;
        } else if (event.type == EV_ABS) {
            if (protocol_b && event.code == ABS_MT_SLOT) slot = event.value;
            else if (slot == 0) {
                if (multitouch && event.code == ABS_MT_TRACKING_ID) {
                    down = event.value >= 0;
                    if (down) have_x = have_y = false;
                } else if (event.code == (multitouch ? ABS_MT_POSITION_X : ABS_X)) {
                    x = event.value;
                    have_x = true;
                } else if (event.code == (multitouch ? ABS_MT_POSITION_Y : ABS_Y)) {
                    y = event.value;
                    have_y = true;
                }
            }
        }
    }

    void read_events(void (*touch)(int, int, bool)) {
        std::array<input_event, 32> events;
        ssize_t bytes = read(fd, events.data(), sizeof(events));
        if (bytes < 0 && (errno == EAGAIN || errno == EINTR)) return;
        if (bytes <= 0 || bytes % sizeof(input_event)) throw std::runtime_error("touch read failed");
        for (size_t i = 0; i < static_cast<size_t>(bytes) / sizeof(input_event); ++i) event(events[i], touch);
    }
};

struct SignalMask {
    sigset_t previous{};
    SignalMask() {
        sigset_t blocked;
        sigemptyset(&blocked);
        sigaddset(&blocked, SIGINT);
        sigaddset(&blocked, SIGTERM);
        if (sigprocmask(SIG_BLOCK, &blocked, &previous) != 0)
            throw std::runtime_error("cannot set signal mask");
    }
    ~SignalMask() { sigprocmask(SIG_SETMASK, &previous, nullptr); }
};

struct Display {
    int fd = -1;
    FBInkConfig options{};
    FBInkState state{};
    int partials = 0;
    int partial_limit = config("CALENDAR_FULL_AFTER", 12, 1, 200);
    WFM_MODE_INDEX_T partial_waveform = waveform("CALENDAR_PARTIAL_WAVEFORM", WFM_GL16);
    WFM_MODE_INDEX_T full_waveform = waveform("CALENDAR_FULL_WAVEFORM", WFM_GC16);
    std::vector<uint8_t> region;
    bool active_update = false;
    bool stats = std::getenv("CALENDAR_REFRESH_LOG") != nullptr;

    ~Display() { if (fd >= 0) fbink_close(fd); }

    void open_display() {
        fd = fbink_open();
        check(fd, "cannot open framebuffer");
        fcntl(fd, F_SETFD, FD_CLOEXEC);
        options.no_viewport = true;
        options.ignore_alpha = true;
        options.is_quiet = true;
        check(fbink_init(fd, &options), "cannot initialize FBInk");
        verify();
    }

    void verify() {
        fb_var_screeninfo variable{};
        fb_fix_screeninfo fixed{};
        if (ioctl(fd, FBIOGET_VSCREENINFO, &variable) < 0
            || ioctl(fd, FBIOGET_FSCREENINFO, &fixed) < 0)
            throw std::runtime_error("cannot read original framebuffer geometry");
        fbink_get_state(&options, &state);
        std::cerr << "framebuffer " << state.device_name << " (" << state.device_codename << ") "
                  << state.screen_width << 'x' << state.screen_height << " bpp=" << state.bpp
                  << " stride=" << state.scanline_stride << " rotation=" << unsigned(state.current_rota)
                  << " inverted=" << state.inverted_grayscale
                  << " offsets=" << variable.xoffset << ',' << variable.yoffset << '\n';
        if (std::strcmp(state.device_codename, "Muscat") != 0
            || state.screen_width != width || state.screen_height != height
            || (state.bpp != 8 && state.bpp != 16 && state.bpp != 32)
            || fixed.type != FB_TYPE_PACKED_PIXELS
            || variable.xoffset != 0 || variable.yoffset != 0
            || state.scanline_stride < width * state.bpp / 8
            || static_cast<uint64_t>(fixed.line_length) * variable.yres > fixed.smem_len)
            throw std::runtime_error("unsupported framebuffer; expected a portrait Kindle PW3");
    }

    void present(const uint8_t *surface, Region dirty, const char *forced_reason) {
        const auto started = std::chrono::steady_clock::now();
        if (active_update) check(fbink_wait_for_complete(fd, LAST_MARKER), "prior E Ink update failed");
        const int area = (dirty.right - dirty.left + 1) * (dirty.bottom - dirty.top + 1);
        const bool large = area > width * height * 3 / 5;
        const bool partial_limit_reached = partials >= partial_limit;
        const bool full = forced_reason || large || partial_limit_reached;
        const char *reason = forced_reason ? forced_reason : large ? "dirty-area"
            : partial_limit_reached ? "partial-limit" : "dirty";
        const unsigned changed_writes = dirty.changed_writes;
        if (full) dirty = {0, 0, width - 1, height - 1};
        const int w = dirty.right - dirty.left + 1;
        const int h = dirty.bottom - dirty.top + 1;
        region.resize(w * h);
        for (int row = 0; row < h; ++row)
            std::copy_n(surface + (dirty.top + row) * width + dirty.left, w, region.data() + row * w);
        options.no_refresh = true;
        check(fbink_print_raw_data(fd, region.data(), w, h, region.size(), dirty.left, dirty.top, &options),
            "framebuffer write failed");
        options.no_refresh = false;
        options.wfm_mode = full ? full_waveform : partial_waveform;
        options.is_flashing = full;
        const auto physical = fbink_get_last_rect(true);
        if (!physical.width || !physical.height) throw std::runtime_error("FBInk returned an empty update region");
        check(fbink_refresh(fd, physical.top, physical.left, physical.width, physical.height, &options),
            "E Ink refresh failed");
        active_update = true;
        partials = full ? 0 : partials + 1;
        if (full) ++display_diagnostics.full;
        else ++display_diagnostics.partial;
        display_diagnostics.last_refresh = std::time(nullptr);
        display_diagnostics.reason = reason;
        display_diagnostics.left = physical.left;
        display_diagnostics.top = physical.top;
        display_diagnostics.width = physical.width;
        display_diagnostics.height = physical.height;
        display_diagnostics.changed_writes = changed_writes;
        if (stats) {
            std::tm utc{};
            char timestamp[32] = "unknown";
            if (gmtime_r(&display_diagnostics.last_refresh, &utc))
                std::strftime(timestamp, sizeof(timestamp), "%Y-%m-%dT%H:%M:%SZ", &utc);
            std::cerr << "refresh " << (full ? "full" : "partial") << " time=" << timestamp
                << " reason=" << reason << " dirty_area=" << area << " changed_writes=" << changed_writes
                << " region=" << physical.left << ',' << physical.top << ',' << physical.width << 'x' << physical.height
                << " waveform=" << unsigned(options.wfm_mode) << " duration_ms="
                << std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count()
                << '\n';
        }
    }
};

int64_t suspended_milliseconds() {
    timespec boot{}, monotonic{};
    constexpr clockid_t linux_boottime = 7; // Linux clock id, absent from the legacy sysroot headers.
    if (clock_gettime(linux_boottime, &boot) != 0 || clock_gettime(CLOCK_MONOTONIC, &monotonic) != 0) return 0;
    return (static_cast<int64_t>(boot.tv_sec) - monotonic.tv_sec) * 1000
        + (boot.tv_nsec - monotonic.tv_nsec) / 1000000;
}

bool suspend_until_alarm(int seconds) {
    std::ifstream alarm("/sys/class/rtc/rtc1/wakealarm");
    if (!alarm || alarm.peek() != std::char_traits<char>::eof()) {
        std::cerr << "Skipping suspend: RTC alarm is unavailable or in use\n";
        return false;
    }
    const auto delay = std::to_string(seconds);
    const char *args[] = {"/bin/busybox", "rtcwake", "-d", "/dev/rtc1", "-m", "mem",
        "-s", delay.c_str(), nullptr};
    pid_t pid;
    const int error = posix_spawn(&pid, args[0], nullptr, nullptr, const_cast<char **>(args), environ);
    if (error) {
        std::cerr << "Cannot start rtcwake: " << std::strerror(error) << '\n';
        return false;
    }
    int status;
    pid_t completed;
    do { completed = waitpid(pid, &status, 0); } while (completed < 0 && errno == EINTR);
    return completed == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}
}

int kindle_idle_seconds() {
    const int seconds = config("CALENDAR_IDLE_SECONDS", 0, 0, 3600);
    if (seconds > 0 && seconds < 5) throw std::runtime_error("CALENDAR_IDLE_SECONDS must be 0 or at least 5");
    return seconds;
}

void run_kindle(const uint8_t *surface, Region &dirty, volatile std::sig_atomic_t &stopping,
    void (*touch)(int, int, bool), int (*process_ui)(), int idle_seconds, bool probe) {
    Display display;
    display.open_display();
    Touchscreen input;
    input.detect();
    if (probe) return;
    if (ioctl(input.fd, EVIOCGRAB, 1) < 0)
        throw std::runtime_error(std::string("cannot grab touchscreen: ") + std::strerror(errno));
    auto suspended = suspended_milliseconds();
    const auto idle_delay = std::chrono::seconds(idle_seconds);
    auto idle_at = Clock::now() + idle_delay;
    const char *forced_reason = "startup";
    auto newly_suspended_ms = [&]() {
        // The PW3 boot clock briefly jumps backwards by ~4.3 s. Total sleep
        // cannot decrease, so its recovery must not count as another wake.
        const auto current = std::max(suspended, suspended_milliseconds());
        const auto asleep = current - suspended;
        suspended = current;
        return asleep;
    };
    auto handle_resume = [&](int64_t asleep, bool scheduled) {
        if (asleep <= 150) return false;
        display_diagnostics.last_wake = std::time(nullptr);
        input.reset(touch);
        if (idle_seconds) app_resumed(std::chrono::milliseconds(asleep));
        const int changes = fbink_reinit(display.fd, &display.options);
        check(changes, "framebuffer reinitialization failed");
        display.verify();
        display.active_update = false;
        if (!scheduled || changes != 0) {
            forced_reason = "resume";
            dirty = {0, 0, width - 1, height - 1};
        }
        if (!scheduled) idle_at = Clock::now() + idle_delay;
        if (display.stats && idle_seconds)
            std::cerr << "wake " << (scheduled ? "scheduled" : "early") << " asleep_ms=" << asleep << '\n';
        return true;
    };
    while (!stopping) {
        int next_ui = process_ui();
        if (!dirty.empty()) {
            display.present(surface, dirty, forced_reason);
            forced_reason = nullptr;
            dirty = {};
        }
        const int next_app = app_wait_ms();
        int next_idle = -1;
        pollfd event{input.fd, POLLIN, 0};
        if (idle_seconds && !input.down && app_can_suspend()) {
            auto remaining = std::chrono::ceil<std::chrono::milliseconds>(idle_at - Clock::now()).count();
            if (remaining > 0) next_idle = static_cast<int>(remaining);
            else if (next_ui < 0 && next_app >= 3000 && poll(&event, 1, 0) == 0) {
                if (display.active_update) {
                    check(fbink_wait_for_complete(display.fd, LAST_MARKER), "prior E Ink update failed");
                    display.active_update = false;
                    continue; // Recompute input and the deadline after the refresh.
                }
                if (stopping) break;
                const int sleep_seconds = next_app / 1000 + (next_app % 1000 != 0);
                const auto before = Clock::now();
                const bool success = suspend_until_alarm(sleep_seconds);
                if (stopping) break;
                const auto asleep = newly_suspended_ms();
                const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - before)
                    .count() + asleep;
                const bool scheduled = success && elapsed >= (sleep_seconds - 1) * 1000;
                if (!handle_resume(asleep, scheduled) || !success) {
                    std::cerr << "Suspend did not complete; retrying after 60 seconds\n";
                    idle_at = Clock::now() + std::chrono::seconds(60);
                }
                continue;
            }
        }
        int wait = -1;
        for (int candidate : {next_ui, next_app, next_idle})
            if (candidate >= 0 && (wait < 0 || candidate < wait)) wait = candidate;
        int ready = 0;
        {
            SignalMask signals;
            if (stopping) break;
            timespec timeout{wait / 1000, (wait % 1000) * 1000000L};
            ready = ppoll(&event, 1, wait < 0 ? nullptr : &timeout, &signals.previous);
        }
        if (stopping) break;
        if (ready < 0 && errno != EINTR) throw std::runtime_error("touch poll failed");
        if (event.revents & (POLLERR | POLLHUP | POLLNVAL)) throw std::runtime_error("touch device disappeared");
        if (handle_resume(newly_suspended_ms(), false)) continue;
        if (ready > 0) {
            idle_at = Clock::now() + idle_delay;
            input.read_events(touch);
        }
    }
    if (display.active_update) check(fbink_wait_for_complete(display.fd, LAST_MARKER), "last E Ink update failed");
}
