#include "host.hpp"
#include "kindle.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#ifdef CALENDAR_SDL
#include <SDL.h>
#endif

DisplayDiagnostics display_diagnostics;
Activity activity;

void Region::include(int x, int y) {
    left = std::min(left, x);
    top = std::min(top, y);
    right = std::max(right, x);
    bottom = std::max(bottom, y);
}

namespace {
volatile std::sig_atomic_t stopping = 0;
using Clock = std::chrono::steady_clock;
const auto started = Clock::now();
bool headless;
uint32_t simulated_tick;
lv_indev_t *pointer;
lv_point_t point{};
bool pressed;
alignas(16) std::array<uint16_t, width * 32> draw_buffer;
std::array<uint8_t, width * height> surface;
Region dirty;
int gray_levels = 256;
unsigned presentations;

uint32_t clock_ms() {
    if (headless) return simulated_tick;
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - started).count();
}

void flush(lv_display_t *display, const lv_area_t *area, uint8_t *pixels) {
    const auto stride = lv_draw_buf_width_to_stride(lv_area_get_width(area), LV_COLOR_FORMAT_RGB565);
    for (int y = area->y1; y <= area->y2; ++y) {
        const auto *row = reinterpret_cast<const uint16_t *>(pixels + (y - area->y1) * stride);
        for (int x = area->x1; x <= area->x2; ++x) {
            unsigned pixel = row[x - area->x1];
            unsigned gray = ((pixel >> 11) * 77 * 255 / 31
                + ((pixel >> 5) & 63) * 150 * 255 / 63 + (pixel & 31) * 29 * 255 / 31) / 256;
            gray = ((gray * (gray_levels - 1) + 127) / 255) * 255 / (gray_levels - 1);
            auto &previous = surface[y * width + x];
            if (previous != gray) {
                previous = gray;
                dirty.include(x, y);
                ++dirty.changed_writes;
            }
        }
    }
    lv_display_flush_ready(display);
}

void initialize() {
    lv_init();
    lv_tick_set_cb(clock_ms);
    auto *display = lv_display_create(width, height);
    lv_display_set_theme(display, nullptr);
    lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(display, draw_buffer.data(), nullptr, sizeof(draw_buffer), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(display, flush);
    dirty.include(0, 0);
    dirty.include(width - 1, height - 1);
    pointer = lv_indev_create();
    lv_indev_set_type(pointer, LV_INDEV_TYPE_POINTER);
    lv_indev_set_long_press_time(pointer, 2000);
    lv_indev_set_mode(pointer, LV_INDEV_MODE_EVENT);
    lv_indev_set_read_cb(pointer, [](lv_indev_t *, lv_indev_data_t *data) {
        data->point = point;
        data->state = pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    });
}

lv_point_t origin{};
bool tracking = false;
bool cancelled = false;

void touch(int x, int y, bool down) {
    if (x < 0 || y < 0) {
        lv_indev_reset(pointer, nullptr);
        tracking = cancelled = pressed = false;
        lv_indev_read(pointer);
        return;
    }
    point = {std::clamp(x, 0, width - 1), std::clamp(y, 0, height - 1)};
    if (!app_uses_discrete_swipes()) {
        pressed = down;
        lv_indev_read(pointer);
        return;
    }
    if (down && !tracking) {
        origin = point;
        tracking = true;
        cancelled = false;
    }
    int dx = point.x - origin.x, dy = point.y - origin.y;
    if (tracking && !cancelled && std::max(std::abs(dx), std::abs(dy)) >= 60) {
        lv_indev_reset(pointer, nullptr);
        cancelled = true;
    }
    pressed = down && !cancelled;
    if (!cancelled || !down) lv_indev_read(pointer);
    if (!down) {
        if (tracking && cancelled) app_swipe(dx, dy);
        tracking = false;
    }
}

int process_ui() {
    service_app();
    auto delay = lv_timer_handler();
    return delay == LV_NO_TIMER_READY ? -1 : static_cast<int>(delay);
}

void snapshot(const std::string &path) {
    std::ofstream file(path, std::ios::binary);
    file << "P5\n" << width << " " << height << "\n255\n";
    file.write(reinterpret_cast<const char *>(surface.data()), surface.size());
    if (!file) throw std::runtime_error("cannot write screenshot");
}

void run_headless() {
    auto render = [] {
        process_ui();
        lv_refr_now(nullptr);
        if (!dirty.empty()) {
            ++presentations;
            dirty = {};
        }
    };
    render();
    for (std::string line; !stopping && std::getline(std::cin, line);) {
        std::istringstream input(line);
        std::string command;
        input >> command;
        if (command == "touch") {
            int x, y, down;
            if (!(input >> x >> y >> down) || (down != 0 && down != 1))
                throw std::runtime_error("expected touch x y down");
            touch(x, y, down);
        } else if (command == "advance") {
            uint32_t elapsed;
            if (!(input >> elapsed)) throw std::runtime_error("expected advance milliseconds");
            simulated_tick += elapsed;
        } else if (command == "shot") {
            std::string path;
            if (!(input >> path)) throw std::runtime_error("expected shot path");
            snapshot(path);
        } else if (command == "stats") {
            std::cout << "presentations " << presentations << std::endl;
        } else if (command == "quit") {
            break;
        } else {
            throw std::runtime_error("unknown headless command");
        }
        render();
    }
}

int setting(const char *name, int fallback, int low, int high) {
    const char *value = std::getenv(name);
    return value ? std::clamp(std::stoi(value), low, high) : fallback;
}

#ifdef CALENDAR_SDL
void run_desktop() {
    const char *scale_value = std::getenv("CALENDAR_SCALE");
    const double scale = scale_value ? std::stod(scale_value) : 0.5;
    if (!(scale >= 0.1 && scale <= 3)) throw std::runtime_error("CALENDAR_SCALE must be between 0.1 and 3");
    unsigned latency = setting("CALENDAR_REFRESH_MS", 0, 0, 5000);
    if (SDL_Init(SDL_INIT_VIDEO) < 0) throw std::runtime_error(SDL_GetError());
    struct Quit { ~Quit() { SDL_Quit(); } } quit;
    SDL_Window *window = SDL_CreateWindow("Kindle Calendar", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        width * scale, height * scale, SDL_WINDOW_RESIZABLE);
    if (!window) throw std::runtime_error(SDL_GetError());
    SDL_Renderer *renderer = SDL_CreateRenderer(window, -1, 0);
    if (!renderer) throw std::runtime_error(SDL_GetError());
    SDL_RenderSetLogicalSize(renderer, width, height);
    SDL_Texture *texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, width, height);
    if (!texture) throw std::runtime_error(SDL_GetError());
    std::vector<uint32_t> rgba(surface.size());
    std::optional<uint32_t> queued;
    while (!stopping) {
        int delay = process_ui();
        if (!dirty.empty() && !queued) queued = clock_ms();
        int remaining = queued ? latency - std::min(latency, clock_ms() - *queued) : 0;
        if (!dirty.empty() && remaining == 0) {
            std::transform(surface.begin(), surface.end(), rgba.begin(),
                [](uint8_t gray) { return 0xff000000u | (0x010101u * gray); });
            SDL_UpdateTexture(texture, nullptr, rgba.data(), width * 4);
            SDL_RenderCopy(renderer, texture, nullptr, nullptr);
            SDL_RenderPresent(renderer);
            dirty = {};
            queued.reset();
        }
        int wait = 1000;
        for (int candidate : {delay, app_wait_ms(), dirty.empty() ? -1 : remaining})
            if (candidate >= 0) wait = std::min(wait, candidate);
        SDL_Event event;
        if (!SDL_WaitEventTimeout(&event, wait)) continue;
        do {
            if (event.type == SDL_QUIT) stopping = 1;
            if (event.type == SDL_MOUSEMOTION && (event.motion.state & SDL_BUTTON_LMASK)) touch(event.motion.x, event.motion.y, true);
            if ((event.type == SDL_MOUSEBUTTONDOWN || event.type == SDL_MOUSEBUTTONUP)
                && event.button.button == SDL_BUTTON_LEFT)
                touch(event.button.x, event.button.y, event.type == SDL_MOUSEBUTTONDOWN);
            if (event.type == SDL_WINDOWEVENT) {
                if (event.window.event == SDL_WINDOWEVENT_EXPOSED) dirty.include(0, 0);
                if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) touch(-1, -1, false);
            }
        } while (SDL_PollEvent(&event));
    }
}
#endif
}

void request_quit() { stopping = 1; }

int main(int argc, char **argv) {
    try {
        std::signal(SIGINT, [](int) { stopping = 1; });
        std::signal(SIGTERM, [](int) { stopping = 1; });
        headless = argc > 1 && std::string(argv[1]) == "--headless";
        gray_levels = headless ? 256 : setting("CALENDAR_GRAY_LEVELS", 256, 2, 256);
        const bool probe = argc > 1 && std::string(argv[1]) == "--probe";
#ifdef CALENDAR_KINDLE
        if (probe) {
            run_kindle(surface.data(), dirty, stopping, touch, process_ui, 0, true);
            return 0;
        }
#else
        if (probe) throw std::runtime_error("--probe requires a Kindle build");
#endif
        initialize();
        struct Session {
            bool app_started = false;
            ~Session() {
                lv_deinit();
                if (app_started) stop_app();
            }
        } session;
        int idle_seconds = 0;
#ifdef CALENDAR_KINDLE
        if (!headless) idle_seconds = kindle_idle_seconds();
#endif
        start_app(argc > 2 ? argv[2] : "build/calendar.js", idle_seconds > 0);
        session.app_started = true;
        if (headless) run_headless();
#ifdef CALENDAR_SDL
        else run_desktop();
#elif defined(CALENDAR_KINDLE)
        else run_kindle(surface.data(), dirty, stopping, touch, process_ui, idle_seconds, false);
#else
        else throw std::runtime_error("select --headless");
#endif
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
