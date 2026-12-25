#pragma once
#include "interpreter.hpp"
#include <string>

namespace lailang {

void register_arduino_stdlib(Environment& globals);

// Transpile Lailang Arduino sketch source (dalla ibda/dawr, pin_mode, ...)
// directly to an Arduino C/C++ sketch (.ino text). Used by the
// `lailang arduino` CLI command and the LaidSketch desktop IDE backend.
std::string arduino_transpile_source(const std::string& src);

}  // namespace lailang
