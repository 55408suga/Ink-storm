CC = gcc
CFLAGS ?= -O2 -DNDEBUG
RAYLIB_DIR ?= $(HOME)/.local/opt/raylib-6.2
BUILD_DIR ?= build
TARGET ?= inkstorm
GL_ENV ?= $(if $(wildcard /dev/dxg),GALLIUM_DRIVER=d3d12,)
MAKEFILE_SELF := $(firstword $(MAKEFILE_LIST))

MODULES := core fluid ecs game audio render app
MODULE_INCLUDES := $(addprefix -Isrc/,$(MODULES))
SOURCES := $(shell find src -type f -name '*.c' | sort)
OBJECTS := $(patsubst src/%.c,$(BUILD_DIR)/obj/%.o,$(SOURCES))

.PHONY: all run clean
all: $(TARGET)

$(TARGET): $(OBJECTS)
	mkdir -p "$(@D)"
	$(CC) $(LDFLAGS) -o "$@" $(OBJECTS) "$(RAYLIB_DIR)/lib/libraylib.a" -lGL -lm -lpthread -ldl -lrt -lX11 $(LDLIBS)

$(BUILD_DIR)/obj/render/%.o $(BUILD_DIR)/obj/app/%.o: RAYLIB_INCLUDE = -isystem "$(RAYLIB_DIR)/include"
SOLVER_VECT_FLAG := $(if $(findstring gcc,$(notdir $(CC))),-fvect-cost-model=cheap,)
$(BUILD_DIR)/obj/fluid/solver.o: EXTRA_CFLAGS = $(SOLVER_VECT_FLAG)

$(BUILD_DIR)/obj/%.o: src/%.c $(MAKEFILE_SELF)
	mkdir -p "$(@D)"
	$(CC) $(CPPFLAGS) -D_DEFAULT_SOURCE $(MODULE_INCLUDES) $(RAYLIB_INCLUDE) \
	    $(CFLAGS) $(EXTRA_CFLAGS) -std=c11 -Wall -Wextra -Wpedantic -Wshadow -MMD -MP -c "$<" -o "$@"

run: $(TARGET)
	$(GL_ENV) ./$(TARGET)

clean:
	rm -rf "$(BUILD_DIR)" "$(TARGET)"

-include $(OBJECTS:.o=.d)
