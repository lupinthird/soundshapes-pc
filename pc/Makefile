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
# The PS3 ELF's Box2D (GCC 4.1.1) fuses multiply-adds in source order; match it
# with hardware FMA. Override with BOX2D_FPFLAGS= on CPUs without FMA.
BOX2D_FPFLAGS ?= -mfma -ffp-contract=fast
# The ELF has no Box2D assertions (no assert strings; ComputeMass and polygon
# Set accept degenerate input), so the library is a release build.
BOX2D_DEFINES := -DNDEBUG

.PHONY: all clean gm_run libgm psarc_extract ss_assets

all: soundshapes

soundshapes: $(OBJS)
	$(CXX) $(CXXFLAGS) -o $@ $(OBJS) $(LDFLAGS)

src/%.o: src/%.cpp
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -c -o $@ $<

$(OBJS): src/host.hpp src/draw.hpp src/gm.hpp src/vfs.hpp src/audio.hpp src/fsa.hpp

clean:
	rm -f $(OBJS) soundshapes
	rm -rf build/gm build/libgm.a build/gm_run build/psarc_extract build/ss_assets \
	  build/box2d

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
	$(CXX) $(CXXFLAGS) $(BOX2D_FPFLAGS) $(BOX2D_DEFINES) -I$(BOX2D_DIR) -c -o $@ $<

gm_run: build/gm_run

build/gm_run: libgm build/box2d/libbox2d_ps3.a src/gm_run.cpp src/box2d_world_bridge.hpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp src/online.cpp src/online.hpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -DSS_BOX2D_EXPERIMENT -I$(BOX2D_DIR) -I$(GM_ROOT)/platform/linux64 -I$(GM_ROOT)/gm -I$(GM_ROOT)/binds -Isrc \
	  -o $@ src/gm_run.cpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp src/online.cpp build/libgm.a build/box2d/libbox2d_ps3.a \
	  $(SYS_LIB_DIRS) $(LDFLAGS) $(shell pkg-config --libs libcurl)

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
