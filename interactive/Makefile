.PHONY: all probe desktop headless test
JOBS ?= 4
CALENDAR_FONTS := build/calendar_font_24.c build/calendar_font_40.c build/calendar_font_bold_24.c
all: desktop
probe: build/deps/ready
	$(MAKE) -j$(JOBS) -f native/build.mk TARGET=desktop build/desktop/probe
desktop: build/deps/ready
	$(MAKE) -j$(JOBS) -f native/build.mk TARGET=desktop build/desktop/calendar
build/deps/ready: tools/dependencies.sh
	sh tools/dependencies.sh
headless: build/deps/ready build/calendar.js build/lvgl-bindings.inc $(CALENDAR_FONTS)
	$(MAKE) -j$(JOBS) -f native/build.mk TARGET=headless build/headless/calendar
test: headless
	$(CXX) -std=c++17 -Inative -Ibuild/deps/lvgl -DLV_CONF_INCLUDE_SIMPLE tests/activity.cpp -o build/activity-test
	build/activity-test
	TZ=UTC node tests/calendar-clock.cjs
	python3 tests/interaction.py
	python3 tests/kindle-lifecycle.py

desktop: build/calendar.js build/lvgl-bindings.inc $(CALENDAR_FONTS)
build/lvgl-bindings.inc build/lvgl.d.ts &: tools/generate.py build/deps/ready
	python3 tools/generate.py build/deps/lvgl build
node_modules/.installed: package-lock.json
	npm ci --ignore-scripts
	touch $@
build/calendar.js: $(wildcard app/*.ts) build/lvgl.d.ts tsconfig.json node_modules/.installed
	node_modules/.bin/tsc

KINDLE_PREFIX := $(abspath build/deps/koxtoolchain/x-tools/arm-kindlepw2-linux-gnueabi/bin/arm-kindlepw2-linux-gnueabi-)
KINDLE_TOOLS = CC=$(KINDLE_PREFIX)gcc CXX=$(KINDLE_PREFIX)g++ AR=$(KINDLE_PREFIX)ar RANLIB=$(KINDLE_PREFIX)ranlib
.PHONY: kindle kindle-probe
kindle: build/deps/ready build/deps/kindle-ready build/calendar.js build/lvgl-bindings.inc $(CALENDAR_FONTS)
	$(MAKE) -j$(JOBS) -f native/build.mk TARGET=kindle $(KINDLE_TOOLS) build/kindle/calendar
kindle-probe: build/deps/ready build/deps/kindle-ready
	$(MAKE) -j$(JOBS) -f native/build.mk TARGET=kindle $(KINDLE_TOOLS) build/kindle/probe
build/deps/kindle-ready: tools/dependencies.sh
	sh tools/dependencies.sh kindle

.PHONY: qemu-preview
qemu-preview: kindle build/qemu-preview
	build/qemu-preview

build/qemu-preview: tools/qemu-preview.cpp
	@mkdir -p $(@D)
	$(CXX) -O2 -std=c++17 $(shell pkg-config --cflags sdl2) $< $(shell pkg-config --libs sdl2) -o $@


build/calendar-font.ttf: build/deps/ready
	tar -xOf build/deps/lvgl.archive lvgl-9.3.0/scripts/built_in_font/Montserrat-Medium.ttf > $@.tmp
	mv $@.tmp $@

build/calendar-font-bold.ttf: build/deps/ready
	tar -xOf build/deps/lvgl.archive lvgl-9.3.0/tests/src/test_files/fonts/Montserrat-Bold.ttf > $@.tmp
	mv $@.tmp $@

define convert_calendar_font
	node_modules/.bin/lv_font_conv --bpp 4 --size $(1) --font $< \
		-r 0x20-0x7e,0xa0-0x24f,0x300-0x36f,0x2000-0x206f \
		--format lvgl --no-compress --no-prefilter --force-fast-kern-format \
		--lv-include lvgl.h -o $@

endef

build/calendar_font_%.c: build/calendar-font.ttf node_modules/.installed Makefile
	$(call convert_calendar_font,$*)

build/calendar_font_bold_24.c: build/calendar-font-bold.ttf node_modules/.installed Makefile
	$(call convert_calendar_font,24)
