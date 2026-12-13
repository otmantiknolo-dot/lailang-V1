#include "lailang_api.hpp"
#include "interpreter.hpp"
#include "lexer.hpp"
#include "parser.hpp"
#include <sstream>

namespace lailang {

EvalResult eval_code(const std::string& source, const EvalOptions& opts) {
    EvalResult res;
    std::ostringstream buf;

    Interpreter interp;
    interp.set_extra_libs_dir(opts.extra_libs_dir);
    interp.set_stop_flag(opts.stop_flag);
    interp.set_output_callback([&](const std::string& chunk) {
        buf << chunk;
        if (opts.on_output) opts.on_output(chunk);
    });
    if (opts.on_input) {
        interp.set_input_callback(opts.on_input);
    }

    try {
        Lexer lexer(source);
        auto tokens = lexer.tokenize();
        Parser parser(std::move(tokens));
        auto stmts = parser.parse();
        interp.execute(stmts, opts.base_dir);
        res.ok = true;
    } catch (const RuntimeError& e) {
        res.ok = false;
        res.error = e.what();
        res.error_line = e.line;
    } catch (const std::exception& e) {
        res.ok = false;
        res.error = e.what();
    }
    res.output = buf.str();
    return res;
}

}  // namespace lailang
