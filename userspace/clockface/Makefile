# Cross-build the clock face as a static binary (runs on Alpine's musl).
#   make LVGL=/path/to/lvgl          (LVGL v9.6: git clone -b v9.6.0 https://github.com/lvgl/lvgl)
# Or build it for this PC, where it draws one view into a picture instead of running
# (tools/clocksim.sh shows them all):
#   make SIM=1 LVGL=/path/to/lvgl
# Or for a browser, as the dashboard's simulator (web/web.c; clang, lld, wasi-libc, and the
# wasm32 builds of libc++, libc++abi and libclang-rt: Ubuntu's packages): clockface.wasm
#   make WEB=1 LVGL=/path/to/lvgl
LVGL    ?= $(HOME)/build/lvgl
ifeq ($(SIM),1)
CC      := gcc
CXX     := g++
AR      := ar
OUT     ?= build-sim
CFLAGS  := -O2 -g -Wall -DSIM -DLV_CONF_INCLUDE_SIMPLE -I. -I$(LVGL)
LDFLAGS := -lm
else ifeq ($(WEB),1)
CC      := clang
CXX     := clang++
OUT     ?= build-web
WASM    := --target=wasm32-wasi
CFLAGS  := $(WASM) -O2 -msimd128 -Wall -DWEB -D_WASI_EMULATED_SIGNAL -DLV_CONF_INCLUDE_SIMPLE -I. -I$(LVGL)
LDFLAGS := $(WASM) -mexec-model=reactor -Wl,-z,stack-size=1048576 -Wl,--strip-all -lsetjmp -lm
else
CC      := aarch64-linux-gnu-gcc
CXX     := aarch64-linux-gnu-g++
AR      := aarch64-linux-gnu-ar
OUT     ?= build
CFLAGS  := -O2 -Wall -DLV_CONF_INCLUDE_SIMPLE -I. -I$(LVGL)
LDFLAGS := -static -lm
endif

# LVGL names its source files in its messages: from lvgl/, not from the home folder of whoever
# builds it (their name would be in every program handed out)
CFLAGS  += -ffile-prefix-map=$(LVGL)=lvgl

CXXFLAGS := $(CFLAGS) -std=c++17
ifeq ($(WEB),1)
# setjmp, for ThorVG: made of WebAssembly's exceptions
CXXFLAGS += -fno-exceptions -fno-rtti -mllvm -wasm-enable-sjlj -include web/nofiles.h
endif

# LVGL, including the ThorVG vector library (C++) for the icons
LVGL_SRCS := $(shell find $(LVGL)/src -type f -name '*.c')
LVGL_CXX_SRCS := $(shell find $(LVGL)/src -type f -name '*.cpp')
LVGL_OBJS := $(patsubst $(LVGL)/%.c,$(OUT)/lvgl/%.o,$(LVGL_SRCS)) \
	     $(patsubst $(LVGL)/%.cpp,$(OUT)/lvgl/%.o,$(LVGL_CXX_SRCS))

OBJS := $(OUT)/main.o $(OUT)/gfx.o $(OUT)/icons.o $(OUT)/glass.o $(OUT)/sky.o $(OUT)/stars.o $(OUT)/astro.o $(OUT)/faces.o

$(OUT)/clockface: $(OBJS) $(OUT)/liblvgl.a
	$(CXX) -o $@ $^ $(LDFLAGS)

# for a browser: the same files, with web/web.h in front of each (no archive: that would take
# LLVM's own ar)
$(OUT)/clockface.wasm: $(OBJS) $(OUT)/web.o $(LVGL_OBJS)
	$(CXX) -o $@ $^ $(LDFLAGS)

$(OUT)/web.o: web/web.c web/web.h astro.h lv_conf.h
	$(CC) $(CFLAGS) -Iweb -c -o $@ $<

$(OUT)/main.o: main.c gfx.h icons.h glass.h sky.h stars.h faces.h ui.h lv_conf.h $(wildcard ha-icons/*.png)
$(OUT)/gfx.o: gfx.c gfx.h lv_conf.h
$(OUT)/icons.o: icons.c icons.h lv_conf.h
$(OUT)/glass.o: glass.c glass.h lv_conf.h
$(OUT)/sky.o: sky.c sky.h gfx.h
$(OUT)/stars.o: stars.c stars.h astro.h gfx.h stars-data/catalogue.h
$(OUT)/astro.o: astro.c astro.h
$(OUT)/faces.o: faces.c faces.h ui.h icons.h glass.h lv_conf.h

ifeq ($(WEB),1)
$(OBJS): web/web.h
$(OBJS): OBJ_FLAGS := -include web/web.h
endif

$(OBJS):
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(OBJ_FLAGS) -c -o $@ $<

$(OUT)/liblvgl.a: $(LVGL_OBJS)
	$(AR) rcs $@ $^

$(OUT)/lvgl/%.o: $(LVGL)/%.c lv_conf.h
	@mkdir -p $(dir $@)
	@$(CC) $(CFLAGS) -w -c -o $@ $<

$(OUT)/lvgl/%.o: $(LVGL)/%.cpp lv_conf.h
	@mkdir -p $(dir $@)
	@$(CXX) $(CXXFLAGS) -w -c -o $@ $<

clean:
	rm -rf $(OUT)

web: $(OUT)/clockface.wasm

.PHONY: clean web
