CXX := g++
CXXFLAGS := -std=c++17 -Wall -Wextra -pedantic $(shell pkg-config --cflags sdl2 SDL2_image wayland-client)
LDFLAGS := $(shell pkg-config --libs sdl2 SDL2_image wayland-client)
TARGET := displayer
SRC := main.cpp detection.cpp

.PHONY: all clean run

all: $(TARGET)

$(TARGET): $(SRC)
	$(CXX) $(CXXFLAGS) -o $@ $(SRC) $(LDFLAGS)

run: $(TARGET)
	./$(TARGET)

clean:
	rm -f $(TARGET)
