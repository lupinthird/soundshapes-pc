CXX ?= g++
CXXFLAGS ?= -std=c++20 -O2 -Wall -Wextra -Wno-unused-parameter
CPPFLAGS += $(shell pkg-config --cflags sdl3 libpng freetype2)
LDFLAGS += $(shell pkg-config --libs sdl3 libpng freetype2) -lGL -lz -lm -pthread

# pkg-config often lists -lSDL3 -lpng16 without -L; on Arch/CachyOS the .so files
# may live only under /usr/lib64 unless you add an explicit search path.
SYS_LIB_DIRS := -L/usr/lib64 -L/usr/lib
PKG_LIBS := $(shell pkg-config --libs sdl3 libpng 2>/dev/null)
PKG_CFLAGS := $(shell pkg-config --cflags sdl3 libpng 2>/dev/null)
GM_ROOT := ../gamemonkeyengine_win/gmsrc/src
GM_CXXFLAGS := -std=c++14 -fpermissive -O2 -I$(GM_ROOT)/platform/linux64 -I$(GM_ROOT)/gm -I$(GM_ROOT)/binds

SRCS = src/main.cpp src/vfs.cpp src/gm.cpp src/draw.cpp src/fsa.cpp src/audio.cpp src/host.cpp
OBJS = $(SRCS:.cpp=.o)

BOX2D_DIR := third_party/box2d-2.1.0
BOX2D_SRCS := $(shell find $(BOX2D_DIR)/Box2D -name '*.cpp' -print)
BOX2D_HEADERS := $(shell find $(BOX2D_DIR)/Box2D -name '*.h' -print)
BOX2D_OBJS := $(patsubst $(BOX2D_DIR)/Box2D/%.cpp,build/box2d/%.o,$(BOX2D_SRCS))

.PHONY: all clean gm_run libgm psarc_extract ss_assets box2d_compat_contract_test box2d_host_contract_test box2d_world_bridge_contract_test audio_contract_test entity_audio_contract_test physics_contract_test sequencer_contract_test alarm_contract_test string_contract_test animation_contract_test draw_contract_test colour_contract_test math_contract_test tick_contract_test entity_manager_contract_test community_levels_contract_test resolution_contract_test

all: soundshapes

soundshapes: $(OBJS)
	$(CXX) $(CXXFLAGS) -o $@ $(OBJS) $(LDFLAGS)

src/%.o: src/%.cpp
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -c -o $@ $<

$(OBJS): src/host.hpp src/draw.hpp src/gm.hpp src/vfs.hpp src/audio.hpp src/fsa.hpp

clean:
	rm -f $(OBJS) soundshapes
	rm -rf build/gm build/libgm.a build/gm_run build/psarc_extract build/ss_assets \
	  build/box2d build/box2d_compat_contract_test build/box2d_host_contract_test build/box2d_world_bridge_contract_test

libgm: build/libgm.a

build/libgm.a:
	mkdir -p build/gm
	@for f in $(GM_ROOT)/gm/*.cpp; do \
	  case $$f in *gmDebugger.cpp) continue;; esac; \
	  o=build/gm/$$(basename $$f .cpp).o; \
	  $(CXX) $(GM_CXXFLAGS) -c -o $$o $$f || exit 1; \
	done
	@for f in $(GM_ROOT)/binds/gmStringLib.cpp $(GM_ROOT)/binds/gmMathLib.cpp $(GM_ROOT)/binds/gmHelpers.cpp; do \
	  o=build/gm/$$(basename $$f .cpp).o; \
	  $(CXX) $(GM_CXXFLAGS) -c -o $$o $$f || exit 1; \
	done
	ar rcs $@ build/gm/*.o

build/box2d/libbox2d_ps3.a: $(BOX2D_OBJS)
	mkdir -p $(@D)
	ar rcs $@ $(BOX2D_OBJS)

$(BOX2D_OBJS): $(BOX2D_HEADERS)

build/box2d/%.o: $(BOX2D_DIR)/Box2D/%.cpp
	mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) -I$(BOX2D_DIR) -c -o $@ $<

box2d_compat_contract_test: build/box2d_compat_contract_test
	./build/box2d_compat_contract_test

build/box2d_compat_contract_test: tests/box2d_compat_contract.cpp build/box2d/libbox2d_ps3.a
	$(CXX) $(CXXFLAGS) -I$(BOX2D_DIR) -o $@ tests/box2d_compat_contract.cpp \
		build/box2d/libbox2d_ps3.a

box2d_world_bridge_contract_test: build/box2d_world_bridge_contract_test
	./build/box2d_world_bridge_contract_test

build/box2d_world_bridge_contract_test: tests/box2d_world_bridge_contract.cpp src/box2d_world_bridge.hpp build/box2d/libbox2d_ps3.a
	$(CXX) $(CXXFLAGS) -I$(BOX2D_DIR) -o $@ tests/box2d_world_bridge_contract.cpp \
		build/box2d/libbox2d_ps3.a

box2d_host_contract_test: build/box2d_host_contract_test
	./build/box2d_host_contract_test

build/box2d_host_contract_test: libgm build/box2d/libbox2d_ps3.a tests/box2d_host_contract.cpp src/gm_run.cpp src/box2d_world_bridge.hpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -DSS_BOX2D_EXPERIMENT -I$(BOX2D_DIR) -I$(GM_ROOT)/platform/linux64 -I$(GM_ROOT)/gm -I$(GM_ROOT)/binds -Isrc \
	  -o $@ tests/box2d_host_contract.cpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp build/libgm.a build/box2d/libbox2d_ps3.a \
	  $(SYS_LIB_DIRS) $(LDFLAGS)

gm_run: build/gm_run

build/gm_run: libgm build/box2d/libbox2d_ps3.a src/gm_run.cpp src/box2d_world_bridge.hpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -DSS_BOX2D_EXPERIMENT -I$(BOX2D_DIR) -I$(GM_ROOT)/platform/linux64 -I$(GM_ROOT)/gm -I$(GM_ROOT)/binds -Isrc \
	  -o $@ src/gm_run.cpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp build/libgm.a build/box2d/libbox2d_ps3.a \
	  $(SYS_LIB_DIRS) $(LDFLAGS)

psarc_extract: build/psarc_extract

build/psarc_extract: src/psarc_extract.cpp src/vfs.cpp src/vfs.hpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) -Isrc -o $@ src/psarc_extract.cpp src/vfs.cpp -lz

# Asset format tool (pc/docs/formats); audio.cpp brings in the SDL3 headers.
SS_ASSETS_SRCS := $(wildcard tools/ss_assets/*.cpp) src/vfs.cpp src/fsa.cpp src/audio.cpp
ss_assets: build/ss_assets

build/ss_assets: $(SS_ASSETS_SRCS) $(wildcard tools/ss_assets/*.hpp tools/ss_assets/*.inc) src/vfs.hpp src/fsa.hpp src/audio.hpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) $(PKG_CFLAGS) -Isrc -Itools/ss_assets -o $@ $(SS_ASSETS_SRCS) $(SYS_LIB_DIRS) $(PKG_LIBS) -lz -lm -pthread

community_levels_contract_test: build/community_levels_contract_test
	./build/community_levels_contract_test

build/community_levels_contract_test: tests/community_levels_contract.cpp src/vfs.cpp src/vfs.hpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) -Isrc -o $@ tests/community_levels_contract.cpp src/vfs.cpp -lz

build/community_level_parser_contract_test: libgm tests/community_level_parser_contract.cpp src/gm_run.cpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -I$(GM_ROOT)/platform/linux64 -I$(GM_ROOT)/gm -I$(GM_ROOT)/binds -Isrc \
	  -o $@ tests/community_level_parser_contract.cpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp build/libgm.a \
	  $(SYS_LIB_DIRS) $(LDFLAGS)

audio_contract_test: build/audio_contract_test
	./build/audio_contract_test

build/audio_contract_test: tests/audio_contract.cpp src/audio.cpp src/audio.hpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -Isrc -o $@ tests/audio_contract.cpp src/audio.cpp \
	  $(SYS_LIB_DIRS) $(LDFLAGS)

resolution_contract_test: build/resolution_contract_test
	./build/resolution_contract_test

build/resolution_contract_test: libgm tests/resolution_contract.cpp src/gm_run.cpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -I$(GM_ROOT)/platform/linux64 -I$(GM_ROOT)/gm -I$(GM_ROOT)/binds -Isrc \
	  -o $@ tests/resolution_contract.cpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp build/libgm.a \
	  $(SYS_LIB_DIRS) $(LDFLAGS)

entity_audio_contract_test: build/entity_audio_contract_test
	./build/entity_audio_contract_test

build/entity_audio_contract_test: libgm tests/entity_audio_contract.cpp src/gm_run.cpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -I$(GM_ROOT)/platform/linux64 -I$(GM_ROOT)/gm -I$(GM_ROOT)/binds -Isrc \
	  -o $@ tests/entity_audio_contract.cpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp build/libgm.a \
	  $(SYS_LIB_DIRS) $(LDFLAGS)

physics_contract_test: build/physics_contract_test
	./build/physics_contract_test

animation_contract_test: build/animation_contract_test
	./build/animation_contract_test

draw_contract_test: build/draw_contract_test
	./build/draw_contract_test

colour_contract_test: build/colour_contract_test
	./build/colour_contract_test

build/colour_contract_test: libgm tests/colour_contract.cpp src/gm_run.cpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -I$(GM_ROOT)/platform/linux64 -I$(GM_ROOT)/gm -I$(GM_ROOT)/binds -Isrc \
	  -o $@ tests/colour_contract.cpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp build/libgm.a \
	  $(SYS_LIB_DIRS) $(LDFLAGS)

math_contract_test: build/math_contract_test
	./build/math_contract_test

tick_contract_test: build/tick_contract_test
	./build/tick_contract_test

entity_manager_contract_test: build/entity_manager_contract_test
	./build/entity_manager_contract_test

build/retail_parity_contract_test: libgm build/box2d/libbox2d_ps3.a tests/retail_parity_contract.cpp src/gm_run.cpp src/box2d_world_bridge.hpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp src/jef.hpp src/draw.hpp src/fsa.hpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -DSS_BOX2D_EXPERIMENT -I$(BOX2D_DIR) -I$(GM_ROOT)/platform/linux64 -I$(GM_ROOT)/gm -I$(GM_ROOT)/binds -Isrc \
	  -o $@ tests/retail_parity_contract.cpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp build/libgm.a build/box2d/libbox2d_ps3.a \
	  $(SYS_LIB_DIRS) $(LDFLAGS)

file_contract_test: build/file_contract_test
	./build/file_contract_test

build/file_contract_test: libgm tests/file_contract.cpp src/gm_run.cpp src/vfs.cpp src/vfs.hpp src/draw.cpp src/fsa.cpp src/audio.cpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -I$(GM_ROOT)/platform/linux64 -I$(GM_ROOT)/gm -I$(GM_ROOT)/binds -Isrc \
	  -o $@ tests/file_contract.cpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp build/libgm.a \
	  $(SYS_LIB_DIRS) $(LDFLAGS)

build/entity_manager_contract_test: libgm tests/entity_manager_contract.cpp src/gm_run.cpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -I$(GM_ROOT)/platform/linux64 -I$(GM_ROOT)/gm -I$(GM_ROOT)/binds -Isrc \
	  -o $@ tests/entity_manager_contract.cpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp build/libgm.a \
	  $(SYS_LIB_DIRS) $(LDFLAGS)

build/tick_contract_test: libgm tests/tick_contract.cpp src/gm_run.cpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -I$(GM_ROOT)/platform/linux64 -I$(GM_ROOT)/gm -I$(GM_ROOT)/binds -Isrc \
	  -o $@ tests/tick_contract.cpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp build/libgm.a \
	  $(SYS_LIB_DIRS) $(LDFLAGS)

build/math_contract_test: libgm tests/math_contract.cpp src/gm_run.cpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -I$(GM_ROOT)/platform/linux64 -I$(GM_ROOT)/gm -I$(GM_ROOT)/binds -Isrc \
	  -o $@ tests/math_contract.cpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp build/libgm.a \
	  $(SYS_LIB_DIRS) $(LDFLAGS)

build/display_gamma_contract_test: tests/display_gamma_contract.cpp src/draw.cpp src/draw.hpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -Isrc -o $@ tests/display_gamma_contract.cpp src/draw.cpp \
	  $(SYS_LIB_DIRS) $(LDFLAGS)

build/player_visual_contract_test: libgm tests/player_visual_contract.cpp src/gm_run.cpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -I$(GM_ROOT)/platform/linux64 -I$(GM_ROOT)/gm -I$(GM_ROOT)/binds -Isrc \
	  -o $@ tests/player_visual_contract.cpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp build/libgm.a \
	  $(SYS_LIB_DIRS) $(LDFLAGS)

build/draw_contract_test: libgm tests/draw_contract.cpp src/gm_run.cpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -I$(GM_ROOT)/platform/linux64 -I$(GM_ROOT)/gm -I$(GM_ROOT)/binds -Isrc \
	  -o $@ tests/draw_contract.cpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp build/libgm.a \
	  $(SYS_LIB_DIRS) $(LDFLAGS)

build/animation_contract_test: libgm tests/animation_contract.cpp src/gm_run.cpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -I$(GM_ROOT)/platform/linux64 -I$(GM_ROOT)/gm -I$(GM_ROOT)/binds -Isrc \
	  -o $@ tests/animation_contract.cpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp build/libgm.a \
	  $(SYS_LIB_DIRS) $(LDFLAGS)

build/physics_contract_test: libgm tests/physics_contract.cpp src/gm_run.cpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -I$(GM_ROOT)/platform/linux64 -I$(GM_ROOT)/gm -I$(GM_ROOT)/binds -Isrc \
	  -o $@ tests/physics_contract.cpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp build/libgm.a \
	  $(SYS_LIB_DIRS) $(LDFLAGS)

sequencer_contract_test: build/sequencer_contract_test
	./build/sequencer_contract_test

build/sequencer_contract_test: libgm tests/sequencer_contract.cpp src/gm_run.cpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -I$(GM_ROOT)/platform/linux64 -I$(GM_ROOT)/gm -I$(GM_ROOT)/binds -Isrc \
	  -o $@ tests/sequencer_contract.cpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp build/libgm.a \
	  $(SYS_LIB_DIRS) $(LDFLAGS)

alarm_contract_test: build/alarm_contract_test
	./build/alarm_contract_test

build/alarm_contract_test: libgm tests/alarm_contract.cpp src/gm_run.cpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -I$(GM_ROOT)/platform/linux64 -I$(GM_ROOT)/gm -I$(GM_ROOT)/binds -Isrc \
	  -o $@ tests/alarm_contract.cpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp build/libgm.a \
	  $(SYS_LIB_DIRS) $(LDFLAGS)

string_contract_test: build/string_contract_test
	./build/string_contract_test

build/string_contract_test: libgm tests/string_contract.cpp src/gm_run.cpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -I$(GM_ROOT)/platform/linux64 -I$(GM_ROOT)/gm -I$(GM_ROOT)/binds -Isrc \
	  -o $@ tests/string_contract.cpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp build/libgm.a \
	  $(SYS_LIB_DIRS) $(LDFLAGS)
