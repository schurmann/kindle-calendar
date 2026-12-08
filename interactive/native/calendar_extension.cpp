#include "runtime_api.hpp"

extern "C" {
LV_FONT_DECLARE(calendar_font_24);
LV_FONT_DECLARE(calendar_font_40);
}

namespace {
// Linked extension. The buffer belongs to the canvas for its entire life.
JSValue canvas(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv) {
    Arguments args(ctx, argc, argv, 3);
    auto *parent = args.object(0);
    int w = args.integer(1), h = args.integer(2);
    if (!args.ok) return JS_EXCEPTION;
    if (w < 1 || w > width || h < 1 || h > height)
        return JS_ThrowRangeError(ctx, "canvas dimensions exceed the display");
    auto *object = lv_canvas_create(parent);
    const size_t bytes = lv_draw_buf_width_to_stride(w, LV_COLOR_FORMAT_RGB565) * h;
    auto *buffer = new uint8_t[bytes]{};
    lv_canvas_set_buffer(object, buffer, w, h, LV_COLOR_FORMAT_RGB565);
    lv_obj_add_event_cb(object, [](lv_event_t *event) {
        delete[] static_cast<uint8_t *>(lv_event_get_user_data(event));
    }, LV_EVENT_DELETE, buffer);
    return wrap(object);
}

JSValue draw_line(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv) {
    Arguments args(ctx, argc, argv, 7);
    auto *object = args.object(0);
    int x1 = args.integer(1), y1 = args.integer(2);
    int x2 = args.integer(3), y2 = args.integer(4);
    int stroke = args.integer(5);
    auto color = args.color(6);
    if (!args.ok) return JS_EXCEPTION;
    if (!lv_obj_check_type(object, &lv_canvas_class))
        return JS_ThrowTypeError(ctx, "expected a canvas");
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.p1 = {x1, y1};
    line.p2 = {x2, y2};
    line.width = stroke;
    line.color = color;
    lv_layer_t layer;
    lv_canvas_init_layer(object, &layer);
    lv_draw_line(&layer, &line);
    lv_canvas_finish_layer(object, &layer);
    return JS_UNDEFINED;
}

JSValue fill_canvas(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv) {
    Arguments args(ctx, argc, argv, 2);
    auto *object = args.object(0);
    auto color = args.color(1);
    if (!args.ok) return JS_EXCEPTION;
    if (!lv_obj_check_type(object, &lv_canvas_class))
        return JS_ThrowTypeError(ctx, "expected a canvas");
    lv_canvas_fill_bg(object, color, LV_OPA_COVER);
    return JS_UNDEFINED;
}

JSValue font(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv) {
    Arguments args(ctx, argc, argv, 1);
    auto *object = args.object(0);
    if (!args.ok) return JS_EXCEPTION;
    lv_obj_set_style_text_font(object, &calendar_font_24, 0);
    return JS_UNDEFINED;
}

}

void register_app_extension(JSValue ext) {
    add(ext, "canvas", canvas, 3);
    add(ext, "line", draw_line, 7);
    add(ext, "fillCanvas", fill_canvas, 2);
    add(ext, "font24", font, 1);
    add(ext, "titleFont", [](JSContext *ctx, JSValueConst, int argc, JSValueConst *argv) {
        Arguments args(ctx, argc, argv, 1);
        auto *object = args.object(0);
        if (!args.ok) return JS_EXCEPTION;
        lv_obj_set_style_text_font(object, &calendar_font_40, 0);
        return JS_UNDEFINED;
    }, 1);
}
