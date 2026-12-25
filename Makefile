CXX = g++
CXXFLAGS = -std=c++20 -O3 -march=native -Wall -Wextra -pedantic -pthread

SRCS = $(wildcard src/*.cpp) $(wildcard src/ai/*.cpp)
TARGET = lailang
LDLIBS = -ldl

all: $(TARGET)

$(TARGET): $(SRCS)
	$(CXX) $(CXXFLAGS) $(SRCS) -o $(TARGET) $(LDLIBS)

asan:
	$(CXX) -std=c++20 -g -fsanitize=address,undefined -Wall -Wextra $(SRCS) -o $(TARGET) $(LDLIBS)

clean:
	rm -f $(TARGET)

install:
	rm -f /usr/local/bin/lailang /usr/local/bin/laipm
	cp $(TARGET) /usr/local/bin/lailang
	cp laipm /usr/local/bin/laipm
	chmod +x /usr/local/bin/lailang /usr/local/bin/laipm
	mkdir -p $(HOME)/.lailang/libs
	cp -r libs/*.lai $(HOME)/.lailang/libs/ 2>/dev/null || true
	mkdir -p /usr/local/share/lailang/src
	cp -r src/*.cpp src/*.hpp /usr/local/share/lailang/src/
