CXX      ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra
SDL_CFLAGS := $(shell sdl2-config --cflags 2>/dev/null)
SDL_LIBS   := $(shell sdl2-config --libs 2>/dev/null || echo -lSDL2)
LDLIBS   = $(SDL_LIBS) -lSDL2_image -lSDL2_ttf -lSDL2_mixer
TARGET   = car_game

all: $(TARGET)

$(TARGET): car_game.cpp
	$(CXX) $(CXXFLAGS) $(SDL_CFLAGS) -o $@ $< $(LDLIBS)

run: $(TARGET)
	./$(TARGET)

clean:
	rm -f $(TARGET)

.PHONY: all run clean
