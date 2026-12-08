#pragma once

#include "host.hpp"
#include <quickjs.h>

struct CString {
    JSContext *context;
    const char *value;
    ~CString() { if (value) JS_FreeCString(context, value); }
    const char *get() const { return value; }
};

struct Arguments {
    bool ok;
    JSContext *context;
    JSValueConst *argv;

    Arguments(JSContext *ctx, int actual, JSValueConst *values, int expected)
        : ok(actual == expected), context(ctx), argv(values) {
        if (!ok) JS_ThrowTypeError(ctx, "expected %d arguments", expected);
    }
    int32_t integer(int index) {
        int32_t value = 0;
        if (ok && JS_ToInt32(context, &value, argv[index])) ok = false;
        return value;
    }
    lv_color_t color(int index) { return lv_color_hex(integer(index)); }
    CString string(int index) {
        const char *value = ok ? JS_ToCString(context, argv[index]) : nullptr;
        if (!value) ok = false;
        return {context, value};
    }
    lv_obj_t *object(int index);
};

void add(JSValue object, const char *name, JSCFunction *function, int arguments);
JSValue wrap(lv_obj_t *object);
void register_app_extension(JSValue native_api);
