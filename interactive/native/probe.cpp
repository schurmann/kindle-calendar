#include "host.hpp"

#include <array>

void start_app(const char *, bool) {
    auto *screen = lv_screen_active();
    auto *label = lv_label_create(screen);
    lv_label_set_text(label, "Touch the canvas");
    lv_obj_center(label);
    auto *canvas = lv_canvas_create(screen);
    alignas(16) static std::array<unsigned char, 240 * 100 * 2> pixels;
    lv_canvas_set_buffer(canvas, pixels.data(), 240, 100, LV_COLOR_FORMAT_RGB565);
    lv_canvas_fill_bg(canvas, lv_color_black(), LV_OPA_COVER);
    lv_obj_align(canvas, LV_ALIGN_CENTER, 0, 100);
    lv_obj_add_flag(canvas, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(canvas, [](lv_event_t *event) {
        lv_label_set_text(static_cast<lv_obj_t *>(lv_event_get_user_data(event)), "Touch received");
    }, LV_EVENT_CLICKED, label);
}

void stop_app() {}
void service_app() {}
int app_wait_ms() { return -1; }
bool app_can_suspend() { return false; }
void app_resumed(std::chrono::milliseconds) {}
bool app_uses_discrete_swipes() { return false; }
void app_swipe(int, int) {}
