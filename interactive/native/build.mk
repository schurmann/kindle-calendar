APP_EXTENSION ?= calendar_extension
DEP := build/deps
LV := $(DEP)/lvgl
JS := $(DEP)/quickjs
OUT := build/$(TARGET)
CPPFLAGS += -I$(LV) -Inative -I$(JS) -DLV_CONF_INCLUDE_SIMPLE
CFLAGS += -O2 -std=gnu11 -MMD -MP
CXXFLAGS += -O2 -std=c++17 -MMD -MP
LDLIBS += -lm -pthread
ifeq ($(TARGET),desktop)
CPPFLAGS += $(shell pkg-config --cflags sdl2) -DCALENDAR_SDL
LDLIBS += $(shell pkg-config --libs sdl2)
endif
ifeq ($(TARGET),kindle)
FBINK := $(DEP)/fbink
CPPFLAGS += -I$(FBINK) -DCALENDAR_KINDLE
LDFLAGS += -static -Wl,--gc-sections
LDLIBS += -lrt
CFLAGS += -ffunction-sections -fdata-sections
CXXFLAGS += -ffunction-sections -fdata-sections
PLATFORM_OBJECTS := $(OUT)/kindle.o $(FBINK)/Release/libfbink.a
$(FBINK)/Release/libfbink.a:
	$(MAKE) -C $(FBINK) KINDLE=1 MINIMAL=1 IMAGE=1 FBINK_VERSION=v1.25.0 CC="$(CC)" AR="$(AR)" RANLIB="$(RANLIB)" staticlib
endif
LV_OBJECTS := $(patsubst $(LV)/%.c,$(OUT)/lvgl/%.o,$(shell find $(LV)/src -name '*.c' ! -path '*/drivers/*' | sort))
JS_OBJECTS := $(addprefix $(OUT)/quickjs/,quickjs.o dtoa.o libregexp.o libunicode.o cutils.o)
$(OUT)/lvgl/%.o: $(LV)/%.c
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(OUT)/quickjs/%.o: $(JS)/%.c
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) -D_GNU_SOURCE -DCONFIG_VERSION='"2025-09-13"' -c $< -o $@
$(OUT)/%.o: native/%.cpp
	@mkdir -p $(@D)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c $< -o $@
$(OUT)/probe: $(OUT)/host.o $(OUT)/probe.o $(LV_OBJECTS) $(PLATFORM_OBJECTS)
	$(CXX) $(LDFLAGS) $^ $(LDLIBS) -o $@
ifeq ($(APP_EXTENSION),calendar_extension)
FONT_OBJECTS := $(OUT)/calendar_font_24.o $(OUT)/calendar_font_40.o $(OUT)/calendar_font_bold_24.o
$(OUT)/calendar_font_%.o: build/calendar_font_%.c
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
endif
$(OUT)/calendar: $(OUT)/host.o $(OUT)/runtime.o $(OUT)/sync.o $(OUT)/$(APP_EXTENSION).o $(FONT_OBJECTS) $(LV_OBJECTS) $(JS_OBJECTS) $(PLATFORM_OBJECTS)
	$(CXX) $(LDFLAGS) $^ $(LDLIBS) -o $@
-include $(LV_OBJECTS:.o=.d) $(JS_OBJECTS:.o=.d) $(wildcard $(OUT)/*.d)

CPPFLAGS += -Ibuild
$(OUT)/runtime.o: build/lvgl-bindings.inc
