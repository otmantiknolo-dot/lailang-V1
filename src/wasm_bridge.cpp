#include "lailang_api.hpp"
#include <string>

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#else
#define EMSCRIPTEN_KEEPALIVE
#endif

static std::string g_wasm_last_output;

extern "C" {

EMSCRIPTEN_KEEPALIVE
const char* lailang_wasm_run(const char* code_ptr) {
    std::string code = code_ptr ? code_ptr : "";
    lailang::EvalOptions opts;
    opts.base_dir = "/";
    opts.extra_libs_dir = "/libs";

    auto res = lailang::eval_code(code, opts);
    g_wasm_last_output = res.output;
    if (!res.ok) {
        if (!g_wasm_last_output.empty() && g_wasm_last_output.back() != '\n') {
            g_wasm_last_output += "\n";
        }
        g_wasm_last_output += "[Khata";
        if (res.error_line > 0) {
            g_wasm_last_output += " f ster " + std::to_string(res.error_line);
        }
        g_wasm_last_output += "] " + res.error + "\n";
    }
    return g_wasm_last_output.c_str();
}

}
