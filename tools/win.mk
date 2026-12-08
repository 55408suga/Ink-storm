# Standalone Windows x64 (MinGW-w64) Makefile for INKSTORM.
# Works both when cross-compiling from Linux (CC=x86_64-w64-mingw32-gcc)
# and natively on Windows MSYS2 MinGW64 (CC=gcc).

ifeq ($(origin CC),default)
CC = x86_64-w64-mingw32-gcc
endif
CFLAGS ?= -O2 -DNDEBUG
RAYLIB_DIR ?= $(HOME)/.local/opt/raylib-6.2-win64
BUILD_DIR ?= build/win64
TARGET ?= $(BUILD_DIR)/inkstorm.exe
WIN_SUBSYSTEM ?= -mwindows
MAKEFILE_SELF := $(firstword $(MAKEFILE_LIST))

MODULES := core fluid ecs game audio render app
MODULE_INCLUDES := $(addprefix -Isrc/,$(MODULES))
SOURCES := $(shell find src -type f -name '*.c' | sort)
OBJECTS := $(patsubst src/%.c,$(BUILD_DIR)/obj/%.o,$(SOURCES))

.PHONY: all clean
all: $(TARGET)

$(TARGET): $(OBJECTS)
	mkdir -p "$(@D)"
	$(CC) $(LDFLAGS) $(WIN_SUBSYSTEM) -static -static-libgcc -o "$@" $(OBJECTS) \
	    "$(RAYLIB_DIR)/lib/libraylib.a" \
	    -lopengl32 -lgdi32 -lwinmm -luser32 -lkernel32 -lshell32 -lm $(LDLIBS)

$(BUILD_DIR)/obj/render/%.o $(BUILD_DIR)/obj/app/%.o: RAYLIB_INCLUDE = -isystem "$(RAYLIB_DIR)/include"
SOLVER_VECT_FLAG := $(if $(findstring gcc,$(notdir $(CC))),-fvect-cost-model=cheap,)
$(BUILD_DIR)/obj/fluid/solver.o: EXTRA_CFLAGS = $(SOLVER_VECT_FLAG)

$(BUILD_DIR)/obj/%.o: src/%.c $(MAKEFILE_SELF)
	mkdir -p "$(@D)"
	$(CC) $(CPPFLAGS) -D_DEFAULT_SOURCE $(MODULE_INCLUDES) $(RAYLIB_INCLUDE) \
	    $(CFLAGS) $(EXTRA_CFLAGS) -std=c11 -Wall -Wextra -Wpedantic -Wshadow -MMD -MP -c "$<" -o "$@"

clean:
	rm -rf "$(BUILD_DIR)"

-include $(OBJECTS:.o=.d)
