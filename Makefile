# Cross-platform Makefile for WEXYRON.
#
#   Linux    make -j"$$(nproc)"
#   macOS    make -j"$$(sysctl -n hw.ncpu)"      (brew install glfw glm)
#   Windows  make           -> delegates to Makefile.windows under MSYS2/MinGW
#
# CMakeLists.txt builds the same sources and is the other supported entry point.

# Windows needs different system libraries, .exe targets and DLL staging, so it
# has its own makefile. Delegate there so a plain `make` works on every platform.
ifneq (,$(filter Windows_NT MINGW% MSYS% CYGWIN%,$(OS) $(shell uname -s)))
include Makefile.windows
else

CXX = g++

# Emit .d files listing every header each object includes, so that editing a
# header (e.g. game.hpp, which defines sizeof(Game)) recompiles every object
# that uses it. Without this, stale objects disagree about the Game layout and
# silently corrupt memory (game members get written at the wrong offsets).
DEPFLAGS = -MMD -MP

# Shared flags. CPPFLAGS is kept separate so the platform blocks below can add
# include paths (Homebrew on macOS) without repeating the common ones.
#
# SpatialKit supplies the continuous (segment/swept) geometry tests used for
# fast projectiles. Prefer the live checkout next to this repository; fall back
# to the vendored header snapshot so CI and fresh clones build without it.
SPATIALKIT_DIR ?= $(if $(wildcard ../Einzelkleinprojekt/spartialkit/include/spatialkit/geometry.hpp),../Einzelkleinprojekt/spartialkit,third_party/spatialkit)
SPATIALKIT_PHYSICS_DIR ?= $(if $(wildcard ../Einzelkleinprojekt/spartialkit/physics/src/world.cpp),../Einzelkleinprojekt/spartialkit/physics,third_party/spatialkit/physics)
CPPFLAGS = -I./include -I./include/stb -I./engine/include -I./src -I$(SPATIALKIT_DIR)/include -I$(SPATIALKIT_PHYSICS_DIR)/include \
           -I./third_party/discord-rpc/include -I./third_party/rapidjson
CXXFLAGS = -std=c++17 -Wall $(CPPFLAGS)

# ── Vulkan backend (NVRHI) ───────────────────────────────────────────────────
# Needs the third_party/nvrhi and third_party/vulkan-headers submodules
# (git submodule update --init). Without them the game builds OpenGL-only.
# Nothing links against the Vulkan loader: GLFW loads it at runtime, so the
# game still starts on machines without Vulkan (it then uses OpenGL).
NVRHI_DIR = third_party/nvrhi
VULKAN_HEADERS_DIR = third_party/vulkan-headers
ifeq ($(and $(wildcard $(NVRHI_DIR)/include/nvrhi/nvrhi.h),$(wildcard $(VULKAN_HEADERS_DIR)/include/vulkan/vulkan.hpp)),)
$(info Vulkan backend disabled: run 'git submodule update --init' to build it)
NVRHI_SOURCES =
NVRHI_EXTRA_ENGINE_SOURCES =
else
CXXFLAGS += -DCUBE_WITH_VULKAN -I$(NVRHI_DIR)/include -I$(VULKAN_HEADERS_DIR)/include
NVRHI_SOURCES = $(filter-out %/dxgi-format.cpp,$(wildcard $(NVRHI_DIR)/src/common/*.cpp \
                $(NVRHI_DIR)/src/vulkan/*.cpp $(NVRHI_DIR)/src/validation/*.cpp))
# These include Vulkan headers unconditionally; skip them (with the whole
# backend) in an OpenGL-only build so no Vulkan SDK is needed.
NVRHI_EXTRA_ENGINE_SOURCES = $(ENGINE_SRC_DIR)/backends/nvrhi/fsr_vulkan.cpp \
                             $(ENGINE_SRC_DIR)/backends/nvrhi/streamline_vulkan.cpp
endif
NVRHI_OBJECTS = $(patsubst $(NVRHI_DIR)/src/%.cpp,$(BUILD_DIR)/nvrhi/%.o,$(NVRHI_SOURCES))
# Presence of the submodules changes CXXFLAGS, not the sources. Make does not
# notice that by itself: after `git submodule update --init` an existing build
# kept the OpenGL-only objects (so selecting VULKAN silently did nothing).
# This stamp forces a rebuild whenever the backend configuration changes.
CONFIG_STAMP = $(BUILD_DIR)/build-config.stamp
CONFIG_KEY = vulkan=$(if $(findstring -DCUBE_WITH_VULKAN,$(CXXFLAGS)),on,off)
# Third-party code: optimised, warnings off (not ours to fix).
NVRHI_CXXFLAGS = -std=c++17 -O2 -w -I$(NVRHI_DIR)/include -I$(VULKAN_HEADERS_DIR)/include \
                 -DNVRHI_WITH_AFTERMATH=0

# Platform-specific libraries.
UNAME_S := $(shell uname -s)
ifeq ($(UNAME_S),Darwin)
    # No libGL on macOS: OpenGL is a framework. Homebrew's prefix is outside
    # the default compiler/linker search paths, and differs per architecture
    # (/opt/homebrew on Apple Silicon, /usr/local on Intel).
    BREW_PREFIX ?= $(shell brew --prefix 2>/dev/null || echo /usr/local)
    CPPFLAGS += -I$(BREW_PREFIX)/include
    LDFLAGS = -L$(BREW_PREFIX)/lib -lglfw \
	-framework OpenGL -framework Cocoa -framework IOKit -framework CoreVideo \
	-pthread
else ifeq ($(UNAME_S),Linux)
    LDFLAGS = -lglfw -lGL -ldl -pthread
else
    $(error Unsupported platform '$(UNAME_S)' — use Makefile.windows on Windows or CMakeLists.txt)
endif

SRC_DIR = src
CORE_DIR = src/core
SYSTEMS_DIR = src/systems
GAME_DIR = src/game
NETWORK_DIR = src/network
UI_DIR = src/ui
ENGINE_SRC_DIR = engine/src
BUILD_DIR = build/obj
LIB_DIR = build/lib
BIN_DIR = build/bin
ENGINE_LIB = $(LIB_DIR)/libcube_engine.a
TARGET = $(BIN_DIR)/game
SERVER_TARGET = $(BIN_DIR)/server

# Source files
CORE_SOURCES = $(CORE_DIR)/game.cpp $(CORE_DIR)/game_input.cpp $(CORE_DIR)/game_console.cpp $(CORE_DIR)/game_loop.cpp $(CORE_DIR)/game_gameplay.cpp $(CORE_DIR)/game_undead.cpp $(CORE_DIR)/game_hud.cpp $(CORE_DIR)/game_menus.cpp $(CORE_DIR)/game_roles.cpp $(CORE_DIR)/game_abilities.cpp $(CORE_DIR)/game_server.cpp $(CORE_DIR)/game_server_menu.cpp $(CORE_DIR)/game_audio.cpp $(CORE_DIR)/game_editor.cpp $(CORE_DIR)/game_vehicles.cpp $(CORE_DIR)/prop_library.cpp $(CORE_DIR)/discord_presence.cpp $(CORE_DIR)/settings.cpp
SYSTEMS_SOURCES = $(SYSTEMS_DIR)/input.cpp $(SYSTEMS_DIR)/weapon.cpp $(SYSTEMS_DIR)/physics.cpp $(SYSTEMS_DIR)/physics_props.cpp $(SYSTEMS_DIR)/enemy.cpp $(SYSTEMS_DIR)/projectile.cpp $(SYSTEMS_DIR)/player.cpp $(SYSTEMS_DIR)/game_state.cpp
NETWORK_SOURCES = $(NETWORK_DIR)/network.cpp $(NETWORK_DIR)/server_config.cpp
GAME_BOT_SOURCES = $(GAME_DIR)/bot.cpp
LOCAL_BOT_SOURCES = $(GAME_DIR)/local_bots.cpp
SERVER_BOT_SOURCES = $(NETWORK_DIR)/server_bots.cpp $(NETWORK_DIR)/server_bomb.cpp
UI_SOURCES = $(UI_DIR)/menu_core.cpp $(UI_DIR)/menu_draw.cpp $(UI_DIR)/menu_input.cpp $(UI_DIR)/menu_pages.cpp
ENGINE_LIB_SOURCES = $(ENGINE_SRC_DIR)/audio_manager.cpp $(ENGINE_SRC_DIR)/camera.cpp $(ENGINE_SRC_DIR)/gltf_model.cpp $(ENGINE_SRC_DIR)/map.cpp $(ENGINE_SRC_DIR)/map_loader.cpp $(ENGINE_SRC_DIR)/renderer.cpp $(ENGINE_SRC_DIR)/render_window.cpp $(ENGINE_SRC_DIR)/graphics_capabilities.cpp $(ENGINE_SRC_DIR)/backends/gl/gl_backend.cpp $(ENGINE_SRC_DIR)/backends/nvrhi/nvrhi_backend.cpp $(ENGINE_SRC_DIR)/backends/nvrhi/vulkan_device.cpp $(NVRHI_EXTRA_ENGINE_SOURCES) $(ENGINE_SRC_DIR)/shader.cpp $(ENGINE_SRC_DIR)/texture.cpp $(ENGINE_SRC_DIR)/font_loader.cpp
MINIAUDIO_SOURCES = third_party/miniaudio/miniaudio.c
MAIN_SOURCES = $(SRC_DIR)/main.cpp
SERVER_SOURCES = server_main.cpp $(NETWORK_SOURCES) $(GAME_BOT_SOURCES) $(SERVER_BOT_SOURCES)
GLAD_SOURCES = glad.c
DISCORD_SOURCES = third_party/discord-rpc/src/discord_rpc.cpp third_party/discord-rpc/src/rpc_connection.cpp third_party/discord-rpc/src/serialization.cpp third_party/discord-rpc/src/discord_register_stub.cpp third_party/discord-rpc/src/connection_unix.cpp
ENGINE_TEST_SOURCES = engine/tests/engine_smoke_test.cpp
SKPHYSICS_OBJECTS = $(BUILD_DIR)/skphysics/spatial_grid.o $(BUILD_DIR)/skphysics/world.o
ALL_SOURCES = $(CORE_SOURCES) $(SYSTEMS_SOURCES) $(NETWORK_SOURCES) $(GAME_BOT_SOURCES) $(UI_SOURCES) $(MAIN_SOURCES)

# Object files
CORE_OBJECTS = $(addprefix $(BUILD_DIR)/core/, $(notdir $(CORE_SOURCES:.cpp=.o)))
SYSTEMS_OBJECTS = $(addprefix $(BUILD_DIR)/systems/, $(notdir $(SYSTEMS_SOURCES:.cpp=.o)))
NETWORK_OBJECTS = $(addprefix $(BUILD_DIR)/network/, $(notdir $(NETWORK_SOURCES:.cpp=.o)))
GAME_BOT_OBJECTS = $(addprefix $(BUILD_DIR)/game/, $(notdir $(GAME_BOT_SOURCES:.cpp=.o)))
LOCAL_BOT_OBJECTS = $(addprefix $(BUILD_DIR)/game/, $(notdir $(LOCAL_BOT_SOURCES:.cpp=.o)))
SERVER_BOT_OBJECTS = $(addprefix $(BUILD_DIR)/network/, $(notdir $(SERVER_BOT_SOURCES:.cpp=.o)))
UI_OBJECTS = $(addprefix $(BUILD_DIR)/ui/, $(notdir $(UI_SOURCES:.cpp=.o)))
ENGINE_LIB_OBJECTS = $(addprefix $(BUILD_DIR)/engine_lib/, $(notdir $(ENGINE_LIB_SOURCES:.cpp=.o))) $(BUILD_DIR)/engine_lib/glad.o $(BUILD_DIR)/engine_lib/miniaudio.o \
                     $(NVRHI_OBJECTS)
DISCORD_OBJECTS = $(addprefix $(BUILD_DIR)/discord/, $(notdir $(DISCORD_SOURCES:.cpp=.o)))
MAIN_OBJECT = $(BUILD_DIR)/main.o
SERVER_MAIN_OBJECT = $(BUILD_DIR)/server_main.o
ALL_OBJECTS = $(CORE_OBJECTS) $(SYSTEMS_OBJECTS) $(NETWORK_OBJECTS) $(GAME_BOT_OBJECTS) $(LOCAL_BOT_OBJECTS) $(UI_OBJECTS) $(DISCORD_OBJECTS) $(MAIN_OBJECT) $(SKPHYSICS_OBJECTS)
SERVER_OBJECTS = $(SERVER_MAIN_OBJECT) $(NETWORK_OBJECTS) $(GAME_BOT_OBJECTS) $(SERVER_BOT_OBJECTS)

all: $(TARGET) $(SERVER_TARGET)

client: $(TARGET)

server: $(SERVER_TARGET)

engine-test: $(BIN_DIR)/engine_smoke_test

# Regression test for the continuous (swept) projectile-vs-body detection.
swept-test: $(BIN_DIR)/swept_hit_test

# Regression test for the optional rigid-body module.
physics-test: $(BIN_DIR)/physics_world_test

$(BIN_DIR)/physics_world_test: tests/physics_world_test.cpp $(BUILD_DIR)/skphysics/spatial_grid.o $(BUILD_DIR)/skphysics/world.o | $(BIN_DIR)
	$(CXX) $(CXXFLAGS) $< $(BUILD_DIR)/skphysics/spatial_grid.o $(BUILD_DIR)/skphysics/world.o -o $@ $(LDFLAGS)

# `deps` is order-only: it runs (and can fail with a helpful message) before
# linking, but never forces a relink or appears in $^.
$(TARGET): $(ALL_OBJECTS) $(ENGINE_LIB) | deps-check $(BIN_DIR)
	$(CXX) $(ALL_OBJECTS) $(ENGINE_LIB) -o $@ $(LDFLAGS)

$(SERVER_TARGET): $(SERVER_OBJECTS) | deps-check $(BIN_DIR)
	$(CXX) $^ -o $@ $(LDFLAGS)

$(BIN_DIR)/engine_smoke_test: $(ENGINE_TEST_SOURCES) $(ENGINE_LIB) | $(BIN_DIR)
	$(CXX) $(CXXFLAGS) $(ENGINE_TEST_SOURCES) $(ENGINE_LIB) -o $@ $(LDFLAGS)

$(BIN_DIR)/swept_hit_test: tests/swept_hit_test.cpp | $(BIN_DIR)
	$(CXX) $(CXXFLAGS) $< -o $@

# Tests that drive the real Game (need a window; run from the project root so
# assets/ resolves). render_capture_test captures/compares frames for renderer
# parity (CUBE_RENDER_API=opengl|vulkan picks the backend).
GAME_TESTS = render_test render_capture_test hud_test menu_smoke_test map_loader_test phase1_regression_test wall_bang_test flamethrower_test grenade_launcher_test undead_test undead_coop_test console_test shield_test role_ability_test
GAME_TEST_OBJECTS = $(filter-out $(MAIN_OBJECT),$(ALL_OBJECTS))
render-tests: $(addprefix $(BIN_DIR)/,$(GAME_TESTS))

$(BIN_DIR)/%_test: tests/%_test.cpp $(GAME_TEST_OBJECTS) $(ENGINE_LIB) | $(BIN_DIR)
	$(CXX) $(CXXFLAGS) $< $(GAME_TEST_OBJECTS) $(ENGINE_LIB) -o $@ $(LDFLAGS)

# Reusable engine library
$(ENGINE_LIB): $(ENGINE_LIB_OBJECTS) | $(LIB_DIR)
	rm -f $@
	ar rcs $@ $(ENGINE_LIB_OBJECTS)

$(BUILD_DIR)/engine_lib/%.o: $(ENGINE_SRC_DIR)/%.cpp $(CONFIG_STAMP) | $(BUILD_DIR)/engine_lib
	$(CXX) $(CXXFLAGS) $(DEPFLAGS) -c $< -o $@

# Optional rigid-body module from the SpatialKit checkout.
$(BUILD_DIR)/skphysics/spatial_grid.o: $(SPATIALKIT_DIR)/src/spatial_grid.cpp | $(BUILD_DIR)/skphysics
	$(CXX) $(CXXFLAGS) $(DEPFLAGS) -c $< -o $@

$(BUILD_DIR)/skphysics/world.o: $(SPATIALKIT_PHYSICS_DIR)/src/world.cpp | $(BUILD_DIR)/skphysics
	$(CXX) $(CXXFLAGS) $(DEPFLAGS) -c $< -o $@

# Render backends (object names are flattened like the other engine sources)
$(BUILD_DIR)/engine_lib/%.o: $(ENGINE_SRC_DIR)/backends/gl/%.cpp $(CONFIG_STAMP) | $(BUILD_DIR)/engine_lib
	$(CXX) $(CXXFLAGS) $(DEPFLAGS) -c $< -o $@

# Vulkan backend sources (compiled empty when the submodules are missing)
$(BUILD_DIR)/engine_lib/%.o: $(ENGINE_SRC_DIR)/backends/nvrhi/%.cpp $(CONFIG_STAMP) | $(BUILD_DIR)/engine_lib
	$(CXX) $(CXXFLAGS) $(DEPFLAGS) -c $< -o $@

# NVRHI (third_party/nvrhi), Vulkan backend only
$(BUILD_DIR)/nvrhi/%.o: $(NVRHI_DIR)/src/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(NVRHI_CXXFLAGS) -c $< -o $@

$(BUILD_DIR)/engine_lib/glad.o: $(GLAD_SOURCES) | $(BUILD_DIR)/engine_lib
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD_DIR)/engine_lib/miniaudio.o: $(MINIAUDIO_SOURCES) | $(BUILD_DIR)/engine_lib
	$(CXX) $(CXXFLAGS) -c $< -o $@

# Core object files
$(BUILD_DIR)/core/%.o: $(CORE_DIR)/%.cpp | $(BUILD_DIR)/core
	$(CXX) $(CXXFLAGS) $(DEPFLAGS) -c $< -o $@

# Systems object files
$(BUILD_DIR)/systems/%.o: $(SYSTEMS_DIR)/%.cpp | $(BUILD_DIR)/systems
	$(CXX) $(CXXFLAGS) $(DEPFLAGS) -c $< -o $@

# Network object files
$(BUILD_DIR)/network/%.o: $(NETWORK_DIR)/%.cpp | $(BUILD_DIR)/network
	$(CXX) $(CXXFLAGS) $(DEPFLAGS) -c $< -o $@

# UI object files
$(BUILD_DIR)/ui/%.o: $(UI_DIR)/%.cpp | $(BUILD_DIR)/ui
	$(CXX) $(CXXFLAGS) $(DEPFLAGS) -c $< -o $@

# Discord RPC object files
$(BUILD_DIR)/discord/%.o: third_party/discord-rpc/src/%.cpp | $(BUILD_DIR)/discord
	$(CXX) $(CXXFLAGS) -Wno-unknown-pragmas $(DEPFLAGS) -c $< -o $@

# Game object files
$(BUILD_DIR)/game/%.o: $(GAME_DIR)/%.cpp | $(BUILD_DIR)/game
	$(CXX) $(CXXFLAGS) $(DEPFLAGS) -c $< -o $@

# Main object file
$(BUILD_DIR)/main.o: $(SRC_DIR)/main.cpp | $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) $(DEPFLAGS) -c $< -o $@

# Server main object file
$(BUILD_DIR)/server_main.o: server_main.cpp | $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) $(DEPFLAGS) -c $< -o $@

# Build configuration stamp: rewrites itself only when the Vulkan/FSR/
# Streamline availability changes, so the objects built with the old flags are
# recompiled (see CONFIG_KEY above).
.PHONY: FORCE
FORCE:

$(CONFIG_STAMP): FORCE | $(BUILD_DIR)
	@printf '%s\n' '$(CONFIG_KEY)' > $@.tmp
	@if cmp -s $@.tmp $@; then rm -f $@.tmp; else mv $@.tmp $@; fi

# Create directories
$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(BUILD_DIR)/core:
	mkdir -p $(BUILD_DIR)/core

$(BUILD_DIR)/systems:
	mkdir -p $(BUILD_DIR)/systems

$(BUILD_DIR)/network:
	mkdir -p $(BUILD_DIR)/network

$(BUILD_DIR)/ui:
	mkdir -p $(BUILD_DIR)/ui

$(BUILD_DIR)/engine_lib:
	mkdir -p $(BUILD_DIR)/engine_lib

$(BUILD_DIR)/skphysics:
	mkdir -p $(BUILD_DIR)/skphysics

$(BUILD_DIR)/game:
	mkdir -p $(BUILD_DIR)/game

$(BUILD_DIR)/discord:
	mkdir -p $(BUILD_DIR)/discord

$(LIB_DIR):
	mkdir -p $(LIB_DIR)

$(BIN_DIR):
	mkdir -p $(BIN_DIR)

clean:
	rm -rf $(BUILD_DIR) $(LIB_DIR) $(BIN_DIR)

# Preflight: fail early with install instructions instead of a bare
# "'GLFW/glfw3.h' file not found" deep in the first compile.
# `deps-check` is silent so it can run as a build prerequisite; `deps` reports.
deps: deps-check
	@echo "Dependencies OK"

deps-check:
	@printf '#include <GLFW/glfw3.h>\n#include <glm/glm.hpp>\n' \
	    | $(CXX) -std=c++17 $(CPPFLAGS) -E -x c++ - >/dev/null 2>&1 \
	    || { \
	        echo "error: GLFW and/or GLM headers not found." >&2; \
	        echo "  macOS          brew install glfw glm" >&2; \
	        echo "  Debian/Ubuntu  sudo apt-get install libglfw3-dev libglm-dev" >&2; \
	        echo "  Arch           sudo pacman -S glfw glm" >&2; \
	        exit 1; \
	    }

run: $(TARGET)
	./$(TARGET)

run-server: $(SERVER_TARGET)
	./$(SERVER_TARGET)

debug: CXXFLAGS += -g -DDEBUG
debug: $(TARGET)

help:
	@echo "Targets:"
	@echo "  all          build client and server (default)"
	@echo "  client       build $(TARGET)"
	@echo "  server       build $(SERVER_TARGET)"
	@echo "  engine-test  build the engine smoke test"
	@echo "  swept-test   build the fast-projectile hit regression test"
	@echo "  run          build and launch the client"
	@echo "  run-server   build and launch the server"
	@echo "  debug        client build with -g -DDEBUG"
	@echo "  deps         check that GLFW/GLM headers are installed"
	@echo "  clean        remove build artifacts"

# Header dependency files produced by -MMD (included after the first target so
# they never become the default goal).
-include $(ALL_OBJECTS:.o=.d)
-include $(SERVER_OBJECTS:.o=.d)
-include $(ENGINE_LIB_OBJECTS:.o=.d)
-include $(DISCORD_OBJECTS:.o=.d)

.DELETE_ON_ERROR:

.PHONY: all clean run run-server debug client server engine-test swept-test physics-test render-tests deps deps-check help

endif # !Windows
