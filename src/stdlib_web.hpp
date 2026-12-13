#pragma once
#include "interpreter.hpp"

namespace lailang {
void register_web_builtins(Environment& globals, Interpreter& interp);
}  // namespace lailang
