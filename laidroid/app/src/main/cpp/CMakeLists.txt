cmake_minimum_required(VERSION 3.22.1)
project(laidroid)

# Real Lailang engine, compiled from the repo sources (no -march=native:
# tensor SIMD is preprocessor-guarded and falls back on ARM).
set(LAILANG_SRC ${CMAKE_CURRENT_SOURCE_DIR}/../../../../../src)
file(GLOB ENGINE_SOURCES ${LAILANG_SRC}/*.cpp ${LAILANG_SRC}/ai/*.cpp)
list(REMOVE_ITEM ENGINE_SOURCES
    ${LAILANG_SRC}/main.cpp
    ${LAILANG_SRC}/wasm_bridge.cpp)

add_library(lailang SHARED ${ENGINE_SOURCES} bridge.cpp)
target_include_directories(lailang PRIVATE ${LAILANG_SRC})
target_compile_features(lailang PRIVATE cxx_std_20)
target_compile_options(lailang PRIVATE -O2 -fexceptions -frtti -Wno-unused-parameter)
find_library(log-lib log)
target_link_libraries(lailang ${log-lib} dl)
