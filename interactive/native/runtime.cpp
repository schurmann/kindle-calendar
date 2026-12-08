#include "runtime_api.hpp"
#include "sync.hpp"

#include <quickjs.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <optional>
#include <stdexcept>
#include <unordered_map>
#ifdef CALENDAR_KINDLE
#include <unistd.h>
#endif

namespace {
JSRuntime *runtime;
JSContext *context;
JSValue globals, frame, swipe, sync_callback, app_wait;
JSClassID object_class;
std::unordered_map<lv_obj_t *, JSValue> objects;
const auto runtime_started = std::chrono::steady_clock::now();

#ifdef CALENDAR_KINDLE
std::optional<int> read_power_property(const char *property) {
    const std::string command = std::string("/bin/busybox timeout -s KILL 1 "
        "/usr/bin/lipc-get-prop com.lab126.powerd ") + property + " 2>/dev/null";
    FILE *pipe = popen(command.c_str(), "r");
    if (!pipe) return std::nullopt;
    int value;
    const bool read = fscanf(pipe, "%d", &value) == 1;
    if (pclose(pipe) != 0 || !read) return std::nullopt;
    return value;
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

void call(JSValue function, int count = 0, JSValue *arguments = nullptr) {
    if (!JS_IsFunction(context, function)) return;
    JSValue result = JS_Call(context, function, globals, count, arguments);
    if (JS_IsException(result)) print_exception();
    JS_FreeValue(context, result);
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
    number("awakeSeconds", std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::steady_clock::now() - runtime_started).count());
    JS_SetPropertyStr(ctx, result, "screensaverInhibited",
        JS_NewBool(ctx, std::getenv("CALENDAR_SCREENSAVER_INHIBITED") != nullptr));
    const auto sync = sync_diagnostics();
    number("lastAttempt", sync.last_attempt);
    number("nextSyncSeconds", sync.next_seconds);
    string("syncError", sync.error.c_str());
    JS_SetPropertyStr(ctx, result, "syncInFlight", JS_NewBool(ctx, sync.in_flight));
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
        const char *path = "/sys/class/power_supply/max77696-battery/";
        std::ifstream capacity(std::string(path) + "capacity");
        int percent;
        if (!(capacity >> percent) || percent < 0 || percent > 100) return JS_NULL;
        std::ifstream status(std::string(path) + "status");
        std::string state;
        std::getline(status, state);
        JSValue result = JS_NewObject(ctx);
        JS_SetPropertyStr(ctx, result, "percent", JS_NewInt32(ctx, percent));
        JS_SetPropertyStr(ctx, result, "status", JS_NewString(ctx, state.empty() ? "Unknown" : state.c_str()));
        return result;
#else
        return JS_NULL;
#endif
    }, 0);
    add(ext, "frontLight", [](JSContext *ctx, JSValueConst, int, JSValueConst *) {
#ifdef CALENDAR_KINDLE
        if (access("/usr/bin/lipc-get-prop", X_OK) || access("/usr/bin/lipc-set-prop", X_OK))
            return JS_NULL;
        const auto maximum = read_power_property("flMaxIntensity");
        const auto level = read_power_property("flIntensity");
        if (!maximum || *maximum <= 0 || !level || *level < 0 || *level > *maximum)
            return JS_NULL;
        JSValue result = JS_NewObject(ctx);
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
        const auto maximum = read_power_property("flMaxIntensity");
        if (!maximum || level < 0 || level > *maximum) return JS_NULL;
        const auto command = "/bin/busybox timeout -s KILL 1 "
            "/usr/bin/lipc-set-prop com.lab126.powerd flIntensity " + std::to_string(level)
            + " >/dev/null 2>&1";
        if (std::system(command.c_str()) != 0) return JS_NULL;
        const auto confirmed = read_power_property("flIntensity");
        if (confirmed && *confirmed >= 0 && *confirmed <= *maximum)
            return JS_NewInt32(ctx, *confirmed);
#else
        (void)level;
#endif
        return JS_NULL;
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

void start_app(const char *script) {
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
    service_sync([](const std::optional<std::string> &snapshot) {
        JSValue value = snapshot ? JS_NewStringLen(context, snapshot->data(), snapshot->size()) : JS_NULL;
        call(sync_callback, 1, &value);
        JS_FreeValue(context, value);
    });
    call(frame);
}
int app_wait_ms() {
    int delay = sync_wait_ms();
    if (!JS_IsFunction(context, app_wait)) return delay;
    JSValue result = JS_Call(context, app_wait, globals, 0, nullptr);
    int32_t frame_delay;
    if (JS_ToInt32(context, &frame_delay, result) == 0 && frame_delay >= 0)
        delay = delay < 0 ? frame_delay : std::min(delay, frame_delay);
    JS_FreeValue(context, result);
    return delay;
}

bool app_uses_discrete_swipes() { return JS_IsFunction(context, swipe); }

void app_swipe(int x, int y) {
    JSValue args[] = {JS_NewInt32(context, x), JS_NewInt32(context, y)};
    call(swipe, 2, args);
}

void stop_app() {
    stop_sync();
    JS_FreeValue(context, sync_callback);
    JS_FreeValue(context, swipe);
    JS_FreeValue(context, frame);
    JS_FreeValue(context, app_wait);
    JS_FreeValue(context, globals);
    JS_FreeContext(context);
    JS_FreeRuntime(runtime);
}
