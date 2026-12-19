cmake_minimum_required(VERSION 3.16)
project(lailang VERSION 8.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(LAILANG_CORE_SRCS
    src/lexer.cpp
    src/parser.cpp
    src/interpreter.cpp
    src/stdlib_web.cpp
    src/sqlaing.cpp
    src/stdlib_gfx_gpu.cpp
    src/stdlib_core_pro.cpp
    src/stdlib_ai.cpp
    src/stdlib_arduino.cpp
    src/vm.cpp
    src/lailang_api.cpp
)

add_library(lailang_core SHARED ${LAILANG_CORE_SRCS})
target_include_directories(lailang_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
set_target_properties(lailang_core PROPERTIES OUTPUT_NAME "lailang")

if(NOT ANDROID AND NOT EMSCRIPTEN)
    find_package(Threads REQUIRED)
    target_link_libraries(lailang_core PUBLIC Threads::Threads)

    add_executable(lailang src/main.cpp)
    target_link_libraries(lailang PRIVATE lailang_core)
endif()
