CXX = g++
CXXFLAGS = -std=c++20 -O3 -march=native -Wall -Wextra -pedantic -pthread

SRCS = src/lexer.cpp src/parser.cpp src/interpreter.cpp src/stdlib_web.cpp src/sqlaing.cpp src/stdlib_gfx_gpu.cpp src/stdlib_core_pro.cpp src/vm.cpp src/main.cpp
TARGET = lailang

all: $(TARGET)

$(TARGET): $(SRCS)
	$(CXX) $(CXXFLAGS) $(SRCS) -o $(TARGET)

asan:
	$(CXX) -std=c++20 -g -fsanitize=address,undefined -Wall -Wextra $(SRCS) -o $(TARGET)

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
