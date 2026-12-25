#pragma once
#include "interpreter.hpp"

namespace lailang {
void register_web_builtins(Environment& globals, Interpreter& interp);

// amri(cmd) runs a shell command, so it is DISABLED by default. The CLI
// (main.cpp) must call this with true only when the user explicitly passes
// --allow-shell; otherwise amri() throws a Darija error naming that flag.
void lailang_set_allow_shell(bool allow);
}  // namespace lailang
