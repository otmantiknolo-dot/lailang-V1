#pragma once
#include <atomic>
#include <functional>
#include <string>

namespace lailang {

struct EvalOptions {
    std::string base_dir = ".";
    std::string extra_libs_dir;
    std::function<void(const std::string&)> on_output;
    std::function<std::string()> on_input;
    std::atomic<bool>* stop_flag = nullptr;
};

struct EvalResult {
    bool ok = true;
    std::string output;
    std::string error;
    int error_line = 0;
};

EvalResult eval_code(const std::string& source, const EvalOptions& opts = {});

}  // namespace lailang
