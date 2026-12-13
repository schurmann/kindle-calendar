#include "runtime_api.hpp"
#include "sync.hpp"
#include "battery.hpp"

#include <quickjs.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <optional>
#include <stdexcept>
#include <unordered_map>
#ifdef CALENDAR_KINDLE
#include "wifi_check.hpp"
#include <cerrno>
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {
JSRuntime *runtime;
JSContext *context;
JSValue globals, frame, swipe, sync_callback, app_wait;
JSClassID object_class;
std::unordered_map<lv_obj_t *, JSValue> objects;
using Clock = std::chrono::steady_clock;

#ifdef CALENDAR_KINDLE
bool lipc_available() {
    return access("/usr/bin/lipc-get-prop", X_OK) == 0 && access("/usr/bin/lipc-set-prop", X_OK) == 0;
}

std::optional<int> read_lipc_int(const char *service, const char *property) {
    const std::string command = std::string("/bin/busybox timeout -s KILL 1 "
        "/usr/bin/lipc-get-prop -i ") + service + ' ' + property + " 2>/dev/null";
    FILE *pipe = popen(command.c_str(), "r");
    if (!pipe) return std::nullopt;
    int value;
    const bool read = fscanf(pipe, "%d", &value) == 1;
    if (pclose(pipe) != 0 || !read) return std::nullopt;
    return value;
}

bool write_lipc_int(const char *service, const char *property, int value) {
    const std::string command = std::string("/bin/busybox timeout -s KILL 1 "
        "/usr/bin/lipc-set-prop -i ") + service + ' ' + property + ' ' + std::to_string(value)
        + " >/dev/null 2>&1";
    return std::system(command.c_str()) == 0;
}

constexpr const char *wireless_service = "com.lab126.cmd";
constexpr const char *wifi_service = "com.lab126.wifid";
constexpr auto wifi_session_duration = std::chrono::minutes(10);
std::optional<Clock::time_point> wifi_session_until, wifi_connect_until;
Clock::time_point wifi_restore_at{}, wifi_check_at{};
bool wifi_restore_failed = false;
bool manage_wifi_for_sync = false;

bool restore_wifi() {
    if (!activity.previous_wifi) return true;
    // Restore in reverse order. Changing the master switch can also change wifid.
    const auto &prior = *activity.previous_wifi;
    if (read_lipc_int(wifi_service, "enable") != prior.wifi)
        write_lipc_int(wifi_service, "enable", prior.wifi);
    if (read_lipc_int(wireless_service, "wirelessEnable") != prior.wireless)
        write_lipc_int(wireless_service, "wirelessEnable", prior.wireless);
    const bool was_retrying = wifi_restore_failed;
    const auto wireless = read_lipc_int(wireless_service, "wirelessEnable");
    const auto wifi = wireless == prior.wireless ? read_lipc_int(wifi_service, "enable") : std::nullopt;
    wifi_restore_failed = !activity.confirm_restoration(wireless, wifi, Clock::now());
    if (wifi_restore_failed) {
        if (!was_retrying) std::cerr << "Wi-Fi settings have not settled; retrying restoration\n";
        wifi_restore_at = Clock::now() + std::chrono::seconds(was_retrying ? 30 : 1);
    }
    return !wifi_restore_failed;
}

bool enable_wifi() {
    if (activity.previous_wifi && !wifi_restore_failed) return true;
    if (!lipc_available()) return false;
    const auto wireless = read_lipc_int(wireless_service, "wirelessEnable");
    const auto wifi = read_lipc_int(wifi_service, "enable");
    if (!wireless || (*wireless != 0 && *wireless != 1) || !wifi || (*wifi != 0 && *wifi != 1)) return false;
    activity.acquire_wifi(*wireless, *wifi, Clock::now());
    if ((!*wireless && !write_lipc_int(wireless_service, "wirelessEnable", 1))
        || (!*wifi && !write_lipc_int(wifi_service, "enable", 1))
        || read_lipc_int(wireless_service, "wirelessEnable") != 1
        || read_lipc_int(wifi_service, "enable") != 1) {
        restore_wifi();
        return false;
    }
    wifi_restore_failed = false;
    wifi_restore_at = {};
    return true;
}

bool wifi_connected() {
    FILE *pipe = popen("/bin/busybox timeout -s KILL 1 "
        "/usr/bin/lipc-get-prop com.lab126.wifid cmState 2>/dev/null", "r");
    bool connected = false;
    if (pipe) {
        char state[32];
        const bool read = fscanf(pipe, "%31s", state) == 1;
        connected = pclose(pipe) == 0 && read && std::strcmp(state, "CONNECTED") == 0;
    }
    return connected;
}

// A probe runs only on Connect or Refresh. Run firmware reads and ping
// outside the LVGL loop. The child execs ping after returning the link data.
struct WifiCheck {
    WifiRecovery recovery;
    WifiLink link;
    Clock::time_point next{};
    pid_t pid = -1;
    int input = -1;
    bool checking = false;
    bool error = false;

    void start() {
        checking = true;
        error = false;
        next = Clock::now();
        recovery.deadline = next + wifi_connect_timeout;
    }

    bool cycling() const { return pid > 0 && input < 0; }

    void cancel() {
        if (pid > 0) {
            // Let the bounded radio reset finish before restoring the lease.
            if (!cycling()) kill(pid, SIGKILL);
            while (waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {}
            if (input >= 0) close(input);
        }
        *this = {};
    }

    void launch() {
        int ends[2];
        if (pipe(ends) != 0) return;
        pid = fork();
        if (pid == 0) {
            close(ends[0]);
            int sink = open("/dev/null", O_WRONLY);
            if (sink >= 0) {
                dup2(sink, STDOUT_FILENO);
                dup2(sink, STDERR_FILENO);
                if (sink > STDERR_FILENO) close(sink);
            }
            try {
                auto sample = wifi_link(wifi_connected());
                if (write(ends[1], &sample, sizeof(sample)) != sizeof(sample)) _exit(2);
                close(ends[1]);
                if (!sample.gateway[0]) _exit(1);
                execl("/bin/busybox", "busybox", "ping", "-q", "-I", "wlan0",
                    "-c", "1", "-W", "2", sample.gateway, static_cast<char *>(nullptr));
            } catch (...) {}
            _exit(2);
        }
        close(ends[1]);
        if (pid < 0) close(ends[0]);
        else {
            input = ends[0];
            fcntl(input, F_SETFD, FD_CLOEXEC);
        }
    }

    void service(Clock::time_point now) {
        if (!checking || now < next) return;
        next = now + std::chrono::milliseconds(300);
        if (pid < 0) {
            launch();
            if (pid > 0) return;
            error = true;
            checking = false;
            return;
        }
        int status = 0;
        const auto done = waitpid(pid, &status, WNOHANG);
        if (!done || (done < 0 && errno == EINTR)) return;
        const bool cycled = cycling();
        pid = -1;
        if (cycled) {
            error = done < 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0;
            checking = !error;
            recovery.reconnected(now);
            return;
        }
        const bool got_link = read(input, &link, sizeof(link)) == sizeof(link);
        close(input);
        input = -1;
        if (!got_link || done < 0 || !WIFEXITED(status) || WEXITSTATUS(status) > 1) {
            error = true;
            checking = false;
            return;
        }
        link.reachable = WEXITSTATUS(status) == 0;
        next = now + std::chrono::seconds(1);
        switch (recovery.decide(now, link.reachable, sync_in_flight() || wifi_connect_until.has_value())) {
        case WifiRecovery::Action::CheckAgain:
            return;
        case WifiRecovery::Action::Reconnect: {
            std::ifstream tcp("/proc/net/tcp");
            if (tcp && !ssh_sockets(tcp, link.ip).established && tcp.eof()) {
                // Don't release the lease or change the master switch.
                pid = fork();
                if (pid == 0) {
                    write_lipc_int(wifi_service, "enable", 0);
                    _exit(write_lipc_int(wifi_service, "enable", 1) ? 0 : 1);
                }
                if (pid > 0) return;
                error = true;
            }
            break;
        }
        case WifiRecovery::Action::Finish:
            break;
        }
        checking = false;
    }
} wifi_check;

SyncAccess sync_access() {
    if (wifi_check.cycling()) return SyncAccess::Wait;
    if (!manage_wifi_for_sync) return SyncAccess::Connected;
    if (sync_wait_ms() != 0) {
        wifi_connect_until.reset();
        return SyncAccess::Wait;
    }
    auto now = Clock::now();
    if (!wifi_connect_until) {
        if (!enable_wifi()) return SyncAccess::CalendarOnly; // Let curl report the transport failure.
        now = Clock::now();
        wifi_connect_until = now + wifi_connect_timeout;
        wifi_check_at = now;
    }
    if (now < wifi_check_at) return SyncAccess::Wait;
    const bool connected = wifi_connected();
    if (connected || Clock::now() >= *wifi_connect_until) {
        wifi_connect_until.reset();
        return connected ? SyncAccess::Connected : SyncAccess::CalendarOnly;
    }
    wifi_check_at = std::min(*wifi_connect_until, Clock::now() + std::chrono::seconds(1));
    return SyncAccess::Wait;
}
#endif

void print_exception() {
    JSValue error = JS_GetException(context);
    const char *description = JS_ToCString(context, error);
    std::cerr << (description ? description : "JavaScript exception") << '\n';
    JS_FreeCString(context, description);
    JS_FreeValue(context, error);
}

}

JSValue wrap(lv_obj_t *object) {
    if (!object) return JS_NULL;
    auto existing = objects.find(object);
    if (existing != objects.end()) return JS_DupValue(context, existing->second);
    JSValue value = JS_NewObjectClass(context, object_class);
    if (JS_IsException(value)) return value;
    JS_SetOpaque(value, object);
    objects.emplace(object, JS_DupValue(context, value));
    lv_obj_add_event_cb(object, [](lv_event_t *event) {
        auto *deleted = lv_event_get_current_target_obj(event);
        auto it = objects.find(deleted);
        JS_SetOpaque(it->second, nullptr);
        JS_FreeValue(context, it->second);
        objects.erase(it);
    }, LV_EVENT_DELETE, nullptr);
    return value;
}

lv_obj_t *Arguments::object(int index) {
    if (!ok) return nullptr;
    auto *value = static_cast<lv_obj_t *>(JS_GetOpaque(argv[index], object_class));
    if (!value) {
        JS_ThrowTypeError(context, "expected a live LVGL object");
        ok = false;
    }
    return value;
}

void add(JSValue object, const char *name, JSCFunction *function, int arguments) {
    JS_SetPropertyStr(context, object, name, JS_NewCFunction(context, function, name, arguments));
}

namespace {
#include "lvgl-bindings.inc"

bool call(JSValue function, int count = 0, JSValue *arguments = nullptr) {
    if (!JS_IsFunction(context, function)) return false;
    JSValue result = JS_Call(context, function, globals, count, arguments);
    if (JS_IsException(result)) print_exception();
    const bool accepted = JS_IsBool(result) && JS_ToBool(context, result);
    JS_FreeValue(context, result);
    return accepted;
}

JSValue on(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv) {
    Arguments args(ctx, argc, argv, 3);
    auto *object = args.object(0);
    auto code = static_cast<lv_event_code_t>(args.integer(1));
    if (!args.ok) return JS_EXCEPTION;
    if (!JS_IsFunction(ctx, argv[2])) return JS_ThrowTypeError(ctx, "expected an event callback");
    auto *callback = new JSValue(JS_DupValue(ctx, argv[2]));
    lv_obj_add_event_cb(object, [](lv_event_t *event) {
        auto *handler = static_cast<JSValue *>(lv_event_get_user_data(event));
        JSValue code = JS_NewInt32(context, lv_event_get_code(event));
        call(*handler, 1, &code);
    }, code, callback);
    lv_obj_add_event_cb(object, [](lv_event_t *event) {
        auto *handler = static_cast<JSValue *>(lv_event_get_user_data(event));
        JS_FreeValue(context, *handler);
        delete handler;
    }, LV_EVENT_DELETE, callback);
    return JS_UNDEFINED;
}

JSValue diagnostics(JSContext *ctx, JSValueConst, int, JSValueConst *) {
    JSValue result = JS_NewObject(ctx);
    auto number = [ctx, result](const char *name, int64_t value) {
        JS_SetPropertyStr(ctx, result, name, JS_NewInt64(ctx, value));
    };
    auto string = [ctx, result](const char *name, const char *value) {
        JS_SetPropertyStr(ctx, result, name, JS_NewString(ctx, value));
    };
    const auto now = std::time(nullptr);
    std::tm local{};
    char clock[64] = "Unknown";
    if (localtime_r(&now, &local)) std::strftime(clock, sizeof(clock), "%Y-%m-%d %H:%M:%S %z", &local);
    const char *zone = std::getenv("TZ");
    string("localTime", clock);
    string("localZone", zone && *zone ? zone : "System default");
    number("awakeSeconds", activity.awake_ms(Clock::now()) / 1000);
    number("asleepSeconds", activity.asleep_ms / 1000);
    JS_SetPropertyStr(ctx, result, "screensaverInhibited",
        JS_NewBool(ctx, std::getenv("CALENDAR_SCREENSAVER_INHIBITED") != nullptr));
    const auto sync = sync_diagnostics();
    number("lastAttempt", sync.last_attempt);
    number("nextSyncSeconds", sync.next_seconds);
    string("syncError", sync.error.c_str());
    bool sync_in_progress = sync.in_flight;
#ifdef CALENDAR_KINDLE
    sync_in_progress |= wifi_connect_until.has_value();
#endif
    JS_SetPropertyStr(ctx, result, "syncInFlight", JS_NewBool(ctx, sync_in_progress));
    const auto &display = display_diagnostics;
    number("full", display.full);
    number("partial", display.partial);
    number("lastWake", display.last_wake);
    number("lastRefresh", display.last_refresh);
    string("refreshReason", display.reason);
    number("changedWrites", display.changed_writes);
    if (display.last_refresh) {
        const auto rectangle = std::to_string(display.left) + "," + std::to_string(display.top) + " "
            + std::to_string(display.width) + "x" + std::to_string(display.height);
        string("refreshRegion", rectangle.c_str());
    } else string("refreshRegion", "");
    return result;
}

void register_api() {
    JSValue api = JS_NewObject(context);
    register_generated(api);
    JS_SetPropertyStr(context, globals, "lv", api);
    JSValue ext = JS_NewObject(context);
    register_app_extension(ext);
    add(ext, "readCache", [](JSContext *ctx, JSValueConst, int, JSValueConst *) {
        auto data = read_cache();
        return data ? JS_NewStringLen(ctx, data->data(), data->size()) : JS_NULL;
    }, 0);
    add(ext, "saveCache", [](JSContext *ctx, JSValueConst, int argc, JSValueConst *argv) {
        Arguments args(ctx, argc, argv, 1);
        auto data = args.string(0);
        if (!args.ok) return JS_EXCEPTION;
        return JS_NewBool(ctx, save_cache(data.get()));
    }, 1);
    add(ext, "remoteEnabled", [](JSContext *ctx, JSValueConst, int, JSValueConst *) {
        return JS_NewBool(ctx, remote_enabled());
    }, 0);
    add(ext, "syncNow", [](JSContext *ctx, JSValueConst, int, JSValueConst *) {
        return JS_NewBool(ctx, request_sync());
    }, 0);
    add(ext, "battery", [](JSContext *ctx, JSValueConst, int, JSValueConst *) {
#ifdef CALENDAR_KINDLE
        const auto battery = read_battery(false);
        if (!battery.percent) return JS_NULL;
        JSValue result = JS_NewObject(ctx);
        JS_SetPropertyStr(ctx, result, "percent", JS_NewInt32(ctx, *battery.percent));
        JS_SetPropertyStr(ctx, result, "status",
            JS_NewString(ctx, battery.status.empty() ? "Unknown" : battery.status.c_str()));
        return result;
#else
        return JS_NULL;
#endif
    }, 0);
    add(ext, "frontLight", [](JSContext *ctx, JSValueConst, int, JSValueConst *) {
#ifdef CALENDAR_KINDLE
        activity.light.reset();
        if (!lipc_available()) return JS_NULL;
        const auto maximum = read_lipc_int("com.lab126.powerd", "flMaxIntensity");
        const auto level = read_lipc_int("com.lab126.powerd", "flIntensity");
        if (!maximum || *maximum <= 0 || !level || *level < 0 || *level > *maximum)
            return JS_NULL;
        JSValue result = JS_NewObject(ctx);
        activity.light = level;
        JS_SetPropertyStr(ctx, result, "level", JS_NewInt32(ctx, *level));
        JS_SetPropertyStr(ctx, result, "maximum", JS_NewInt32(ctx, *maximum));
        return result;
#else
        return JS_NULL;
#endif
    }, 0);
    add(ext, "setFrontLight", [](JSContext *ctx, JSValueConst, int argc, JSValueConst *argv) {
        Arguments args(ctx, argc, argv, 1);
        const auto level = args.integer(0);
        if (!args.ok) return JS_EXCEPTION;
#ifdef CALENDAR_KINDLE
        const auto maximum = read_lipc_int("com.lab126.powerd", "flMaxIntensity");
        if (!maximum || level < 0 || level > *maximum) return JS_NULL;
        if (!write_lipc_int("com.lab126.powerd", "flIntensity", level)) return JS_NULL;
        const auto confirmed = read_lipc_int("com.lab126.powerd", "flIntensity");
        if (confirmed && *confirmed >= 0 && *confirmed <= *maximum) {
            activity.light = confirmed;
            return JS_NewInt32(ctx, *confirmed);
        }
        activity.light.reset();
#else
        (void)level;
#endif
        return JS_NULL;
    }, 1);
    add(ext, "wifiSession", [](JSContext *ctx, JSValueConst, int, JSValueConst *) {
#ifdef CALENDAR_KINDLE
        if (!wifi_session_until && !wifi_restore_failed && !lipc_available()) return JS_NULL;
        const auto minutes = wifi_session_until ? std::chrono::ceil<std::chrono::minutes>(
            *wifi_session_until - Clock::now()).count() : 0;
        const char *state = wifi_restore_failed ? "restore-error" : !wifi_session_until ? "inactive"
            : wifi_check.error ? "check-error" : !wifi_check.checking ? wifi_check.link.state()
            : wifi_check.cycling() || wifi_check.recovery.retried ? "reconnecting" : "connecting";
        JSValue result = JS_NewObject(ctx);
        JS_SetPropertyStr(ctx, result, "state", JS_NewString(ctx, state));
        JS_SetPropertyStr(ctx, result, "ip", JS_NewString(ctx, wifi_check.link.ip));
        JS_SetPropertyStr(ctx, result, "ssh", JS_NewBool(ctx, wifi_check.link.listening));
        JS_SetPropertyStr(ctx, result, "minutes", JS_NewInt32(ctx, minutes));
        return result;
#else
        return JS_NULL;
#endif
    }, 0);
    add(ext, "refreshWifi", [](JSContext *, JSValueConst, int, JSValueConst *) {
#ifdef CALENDAR_KINDLE
        if (wifi_session_until && !wifi_check.checking) wifi_check.start();
#endif
        return JS_UNDEFINED;
    }, 0);
    add(ext, "setWifiSession", [](JSContext *ctx, JSValueConst, int argc, JSValueConst *argv) {
        Arguments args(ctx, argc, argv, 1);
        if (!args.ok) return JS_EXCEPTION;
#ifdef CALENDAR_KINDLE
        if (JS_ToBool(ctx, argv[0])) {
            if (!enable_wifi()) return JS_FALSE;
            wifi_session_until = Clock::now() + wifi_session_duration;
            wifi_check.start();
        } else {
            wifi_session_until.reset();
            wifi_check.cancel();
            wifi_restore_at = {};
        }
        return JS_TRUE;
#else
        return JS_NewBool(ctx, false);
#endif
    }, 1);
    add(ext, "on", on, 3);
    add(ext, "diagnostics", diagnostics, 0);
    add(ext, "quit", [](JSContext *, JSValueConst, int, JSValueConst *) {
        request_quit();
        return JS_UNDEFINED;
    }, 0);
    add(ext, "wallTime", [](JSContext *ctx, JSValueConst, int, JSValueConst *) {
        const char *fixed = std::getenv("CALENDAR_TEST_NOW");
        if (fixed) return JS_NewString(ctx, fixed);
        std::time_t now = std::time(nullptr);
        char buffer[12]{};
        std::tm local{};
        localtime_r(&now, &local);
        std::strftime(buffer, sizeof(buffer), "%Y-%m-%d", &local);
        return JS_NewString(ctx, buffer);
    }, 0);
    JS_SetPropertyStr(context, ext, "CLICKED", JS_NewInt32(context, LV_EVENT_CLICKED));
    JS_SetPropertyStr(context, ext, "LONG_PRESSED", JS_NewInt32(context, LV_EVENT_LONG_PRESSED));
    JS_SetPropertyStr(context, ext, "SCROLLABLE", JS_NewInt32(context, LV_OBJ_FLAG_SCROLLABLE));
    JS_SetPropertyStr(context, ext, "CLICKABLE", JS_NewInt32(context, LV_OBJ_FLAG_CLICKABLE));
    JS_SetPropertyStr(context, ext, "DOT", JS_NewInt32(context, LV_LABEL_LONG_MODE_DOTS));
    JS_SetPropertyStr(context, globals, "native", ext);
}
}

void start_app(const char *script, bool manage_sync_wifi) {
#ifdef CALENDAR_KINDLE
    manage_wifi_for_sync = manage_sync_wifi;
#else
    (void)manage_sync_wifi;
#endif
    std::ifstream file(script);
    if (!file) throw std::runtime_error(std::string("cannot read application ") + script);
    const std::string source{std::istreambuf_iterator<char>(file), {}};
    runtime = JS_NewRuntime();
    if (!runtime) throw std::runtime_error("cannot initialize QuickJS");
    JS_SetMemoryLimit(runtime, 32 * 1024 * 1024);
    context = JS_NewContext(runtime);
    if (!context) throw std::runtime_error("cannot initialize JavaScript context");
    JS_NewClassID(&object_class);
    JSClassDef definition{};
    definition.class_name = "LvObject";
    JS_NewClass(runtime, object_class, &definition);
    globals = JS_GetGlobalObject(context);
    start_sync();
    register_api();
    JSValue result = JS_Eval(context, source.data(), source.size(), script, JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(result)) {
        print_exception();
        throw std::runtime_error("application startup failed");
    }
    JS_FreeValue(context, result);
    frame = JS_GetPropertyStr(context, globals, "appFrame");
    app_wait = JS_GetPropertyStr(context, globals, "appWait");
    swipe = JS_GetPropertyStr(context, globals, "appSwipe");
    sync_callback = JS_GetPropertyStr(context, globals, "appSync");
}

void service_app() {
#ifdef CALENDAR_KINDLE
    const auto access = sync_access();
#else
    const auto access = SyncAccess::Connected;
#endif
    service_sync([](const std::optional<std::string> &snapshot) {
        JSValue value = snapshot ? JS_NewStringLen(context, snapshot->data(), snapshot->size()) : JS_NULL;
        const bool accepted = call(sync_callback, 1, &value);
        JS_FreeValue(context, value);
        return accepted;
    }, access);
#ifdef CALENDAR_KINDLE
    const auto now = Clock::now();
    if (wifi_session_until && now >= *wifi_session_until) {
        wifi_session_until.reset();
        wifi_check.cancel();
    }
    if (wifi_session_until) wifi_check.service(now);
    if (activity.previous_wifi && !wifi_session_until && !wifi_connect_until && !sync_in_flight() && now >= wifi_restore_at)
        restore_wifi();
#endif
    call(frame);
}
int app_wait_ms() {
    int delay = sync_wait_ms();
#ifdef CALENDAR_KINDLE
    const auto now = Clock::now();
    auto wait_until = [now](Clock::time_point deadline) {
        return static_cast<int>(std::max<int64_t>(0,
            std::chrono::ceil<std::chrono::milliseconds>(deadline - now).count()));
    };
    if (wifi_check.cycling()) delay = wait_until(wifi_check.next);
    else if (wifi_connect_until) delay = wait_until(wifi_check_at);
    if (wifi_session_until) {
        const int wifi_wait = wait_until(wifi_check.checking ? std::min(wifi_check.next, *wifi_session_until) : *wifi_session_until);
        delay = delay < 0 ? wifi_wait : std::min(delay, wifi_wait);
    } else if (activity.previous_wifi && !wifi_connect_until && !sync_in_flight()) {
        const int wifi_wait = wait_until(wifi_restore_at);
        delay = delay < 0 ? wifi_wait : std::min(delay, wifi_wait);
    }
#endif
    if (!JS_IsFunction(context, app_wait)) return delay;
    JSValue result = JS_Call(context, app_wait, globals, 0, nullptr);
    int32_t frame_delay;
    if (JS_ToInt32(context, &frame_delay, result) == 0 && frame_delay >= 0)
        delay = delay < 0 ? frame_delay : std::min(delay, frame_delay);
    JS_FreeValue(context, result);
    return delay;
}

bool app_can_suspend() {
#ifdef CALENDAR_KINDLE
    if (activity.previous_wifi) return false;
#endif
    return !sync_in_flight();
}

void app_resumed(std::chrono::milliseconds asleep) { sync_resumed(asleep); }

bool app_uses_discrete_swipes() { return JS_IsFunction(context, swipe); }

void app_swipe(int x, int y) {
    JSValue args[] = {JS_NewInt32(context, x), JS_NewInt32(context, y)};
    call(swipe, 2, args);
}

void stop_app() {
    stop_sync();
#ifdef CALENDAR_KINDLE
    wifi_check.cancel();
    if (!restore_wifi()) std::cerr << "Could not restore Wi-Fi settings\n";
#endif
    JS_FreeValue(context, sync_callback);
    JS_FreeValue(context, swipe);
    JS_FreeValue(context, frame);
    JS_FreeValue(context, app_wait);
    JS_FreeValue(context, globals);
    JS_FreeContext(context);
    JS_FreeRuntime(runtime);
}
