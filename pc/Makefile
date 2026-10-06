CXX ?= g++
CXXFLAGS ?= -std=c++20 -O2 -Wall -Wextra -Wno-unused-parameter
CPPFLAGS += $(shell pkg-config --cflags sdl3 libpng freetype2)
LDFLAGS += $(shell pkg-config --libs sdl3 libpng freetype2) -lGL -lz -lm -pthread

SRCS = src/main.cpp src/vfs.cpp src/gm.cpp src/draw.cpp src/fsa.cpp src/audio.cpp src/host.cpp
OBJS = $(SRCS:.cpp=.o)

.PHONY: all clean

all: soundshapes

soundshapes: $(OBJS)
	$(CXX) $(CXXFLAGS) -o $@ $(OBJS) $(LDFLAGS)

src/%.o: src/%.cpp
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -c -o $@ $<

$(OBJS): src/host.hpp src/draw.hpp src/gm.hpp src/vfs.hpp src/audio.hpp src/fsa.hpp

clean:
	rm -f $(OBJS) soundshapes
