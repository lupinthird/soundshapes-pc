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
GM_CXXFLAGS := -std=c++14 -fpermissive -O2 -I$(GM_ROOT)/platform/linux64 -I$(GM_ROOT)/gm

SRCS = src/main.cpp src/vfs.cpp src/gm.cpp src/draw.cpp src/fsa.cpp src/audio.cpp src/host.cpp
OBJS = $(SRCS:.cpp=.o)

.PHONY: all clean gm_run libgm psarc_extract

all: soundshapes

soundshapes: $(OBJS)
	$(CXX) $(CXXFLAGS) -o $@ $(OBJS) $(LDFLAGS)

src/%.o: src/%.cpp
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -c -o $@ $<

$(OBJS): src/host.hpp src/draw.hpp src/gm.hpp src/vfs.hpp src/audio.hpp src/fsa.hpp

clean:
	rm -f $(OBJS) soundshapes
	rm -rf build/gm build/libgm.a build/gm_run build/psarc_extract

libgm: build/libgm.a

build/libgm.a:
	mkdir -p build/gm
	@for f in $(GM_ROOT)/gm/*.cpp; do \
	  case $$f in *gmDebugger.cpp) continue;; esac; \
	  o=build/gm/$$(basename $$f .cpp).o; \
	  $(CXX) $(GM_CXXFLAGS) -c -o $$o $$f || exit 1; \
	done
	ar rcs $@ build/gm/*.o

gm_run: build/gm_run

build/gm_run: libgm src/gm_run.cpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -I$(GM_ROOT)/platform/linux64 -I$(GM_ROOT)/gm -Isrc \
	  -o $@ src/gm_run.cpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp build/libgm.a \
	  $(SYS_LIB_DIRS) $(LDFLAGS)

psarc_extract: build/psarc_extract

build/psarc_extract: src/psarc_extract.cpp src/vfs.cpp src/vfs.hpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) -Isrc -o $@ src/psarc_extract.cpp src/vfs.cpp -lz
