#include "interpreter.hpp"
#include "laic_codec.hpp"
#include "stdlib_web.hpp"
#include "sqlaing.hpp"
#include "stdlib_gfx_gpu.hpp"
#include "stdlib_core_pro.hpp"
#include "stdlib_ai.hpp"
#include "stdlib_arduino.hpp"
#include "stdlib_crypto.hpp"
#include "stdlib_http_client.hpp"
#include "ai/tensor.hpp"
#include "stdlib_ffi.hpp"
#include "vm.hpp"
#include "lexer.hpp"
#include "parser.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>

namespace lailang {

static bool deep_equal(const Value& a, const Value& b, int depth = 0) {
    if (depth > 32) return false;
    if (a.is_none() && b.is_none()) return true;
    if (a.is_number() && b.is_number()) return std::get<double>(a.data) == std::get<double>(b.data);
    if (a.is_string() && b.is_string()) return std::get<std::string>(a.data) == std::get<std::string>(b.data);
    if (a.is_bool() && b.is_bool()) return std::get<bool>(a.data) == std::get<bool>(b.data);
    if (a.is_list() && b.is_list()) {
        const auto& la = *std::get<ListPtr>(a.data);
        const auto& lb = *std::get<ListPtr>(b.data);
        if (la.size() != lb.size()) return false;
        for (size_t i = 0; i < la.size(); ++i) {
            if (!deep_equal(la[i], lb[i], depth + 1)) return false;
        }
        return true;
    }
    if (a.is_dict() && b.is_dict()) {
        const auto& da = *std::get<DictPtr>(a.data);
        const auto& db = *std::get<DictPtr>(b.data);
        if (da.size() != db.size()) return false;
        for (const auto& kv : da) {
            auto it = db.find(kv.first);
            if (it == db.end() || !deep_equal(kv.second, it->second, depth + 1)) return false;
        }
        return true;
    }
    return false;
}

bool Value::is_truthy() const {
    if (is_none()) return false;
    if (is_bool()) return std::get<bool>(data);
    if (is_number()) return std::get<double>(data) != 0.0;
    if (is_string()) return !std::get<std::string>(data).empty();
    if (is_list()) return !std::get<ListPtr>(data)->empty();
    if (is_dict()) return !std::get<DictPtr>(data)->empty();
    return true;
}

std::string Value::to_string() const {
    if (is_none()) return "walo";
    if (is_bool()) return std::get<bool>(data) ? "sah" : "ghalat";
    if (is_number()) {
        double d = std::get<double>(data);
        if (std::floor(d) == d && std::abs(d) < 1e15) {
            return std::to_string(static_cast<long long>(d));
        }
        std::ostringstream oss;
        oss << d;
        return oss.str();
    }
    if (is_string()) return std::get<std::string>(data);
    if (is_list()) {
        const auto& vec = *std::get<ListPtr>(data);
        std::string out = "[";
        for (size_t i = 0; i < vec.size(); ++i) {
            if (i > 0) out += ", ";
            out += vec[i].is_string() ? ("\"" + vec[i].to_string() + "\"") : vec[i].to_string();
        }
        out += "]";
        return out;
    }
    if (is_dict()) {
        const auto& mp = *std::get<DictPtr>(data);
        std::string out = "{";
        bool first = true;
        for (const auto& [k, v] : mp) {
            if (!first) out += ", ";
            first = false;
            out += "\"" + k + "\": " + (v.is_string() ? ("\"" + v.to_string() + "\"") : v.to_string());
        }
        out += "}";
        return out;
    }
    if (std::holds_alternative<std::shared_ptr<LailangFunc>>(data)) {
        return "<wadifa " + std::get<std::shared_ptr<LailangFunc>>(data)->decl->name + ">";
    }
    if (std::holds_alternative<std::shared_ptr<LailangClass>>(data)) {
        return "<klas " + std::get<std::shared_ptr<LailangClass>>(data)->name + ">";
    }
    if (is_instance()) {
        return "<kain " + std::get<std::shared_ptr<LailangInstance>>(data)->klass->name + ">";
    }
    return "<wadifa_dakhiliya>";
}

std::string Value::type_name() const {
    if (is_none()) return "walo";
    if (is_bool()) return "mantiq";
    if (is_number()) return "raqm";
    if (is_string()) return "nas";
    if (is_list()) return "lista";
    if (is_dict()) return "daftar";
    if (std::holds_alternative<std::shared_ptr<LailangClass>>(data)) return "klas";
    if (is_instance()) return std::get<std::shared_ptr<LailangInstance>>(data)->klass->name;
    return "wadifa";
}

Interpreter::Interpreter() {
    globals_ = std::make_shared<Environment>();
    tracked_envs_.push_back(globals_);
    env_ = globals_;
    register_builtins();
    register_web_builtins(*globals_, *this);
    register_sqlaing_builtins(*globals_);
    register_gfx_gpu_stdlib(*globals_);
    register_core_pro_stdlib(*globals_);
    register_ai_stdlib(*globals_);
    register_arduino_stdlib(*globals_);
    register_crypto_stdlib(*globals_);
    register_http_client_stdlib(*globals_);
    register_tensor_stdlib(*globals_);
    register_ffi_stdlib(*globals_);
    // Tri-Mode builtin aliases (English + French -> Darija)
    auto alias = [&](const char* dst, const char* src) {
        try { globals_->set(dst, globals_->get(src, 0)); } catch (...) {}
    };
    alias("print", "tba3"); alias("write", "tba3"); alias("ecrire", "tba3"); alias("afficher", "tba3");
    alias("str", "nas"); alias("text", "nas"); alias("texte", "nas");
    alias("num", "raqm"); alias("number", "raqm"); alias("nombre", "raqm");
    alias("len", "tol"); alias("length", "tol"); alias("longueur", "tol");
    alias("append", "zid"); alias("push", "zid"); alias("ajouter", "zid");
    alias("range", "hata"); alias("plage", "hata");
}

Interpreter::~Interpreter() {
    for (auto& w : tracked_envs_) {
        if (auto e = w.lock()) e->clear();
    }
}

void Interpreter::emit_output(const std::string& text) const {
    if (output_cb_) {
        output_cb_(text);
    } else {
        std::cout << text << std::flush;
    }
}

std::string Interpreter::read_input() const {
    if (input_cb_) {
        return input_cb_();
    }
    std::string input;
    std::getline(std::cin, input);
    return input;
}

void Interpreter::register_builtins() {
    auto ktb_fn = std::make_shared<NativeFunc>(NativeFunc{
        "tba3", -1, [this](Interpreter&, const std::vector<Value>& args, int) -> Value {
            std::string out;
            for (size_t i = 0; i < args.size(); ++i) { if (i > 0) out += " "; out += args[i].to_string(); }
            out += "\n"; emit_output(out); return Value();
        }
    });
    globals_->set("tba3", ktb_fn);
    globals_->set("ktb", std::make_shared<NativeFunc>(NativeFunc{
        "ktb", -1,
        [this](Interpreter&, const std::vector<Value>& args, int) -> Value {
            std::string out;
            for (size_t i = 0; i < args.size(); ++i) {
                if (i > 0) out += " ";
                out += args[i].to_string();
            }
            out += "\n";
            emit_output(out);
            return Value();
        }
    }));

    globals_->set("qra", std::make_shared<NativeFunc>(NativeFunc{
        "qra", -1,
        [this](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (args.size() > 1) throw RuntimeError("qra() katakhod 0 aw 1 argument", line);
            if (args.size() == 1) emit_output(args[0].to_string());
            return Value(read_input());
        }
    }));

    globals_->set("dkhel", globals_->get("qra", 0));
    globals_->set("tol", std::make_shared<NativeFunc>(NativeFunc{
        "tol", 1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (args[0].is_string()) return Value(static_cast<double>(std::get<std::string>(args[0].data).size()));
            if (args[0].is_list()) return Value(static_cast<double>(std::get<ListPtr>(args[0].data)->size()));
            if (args[0].is_dict()) return Value(static_cast<double>(std::get<DictPtr>(args[0].data)->size()));
            throw RuntimeError("tol() katkhdem m3a nas, lista, aw daftar", line);
        }
    }));

    globals_->set("naw", std::make_shared<NativeFunc>(NativeFunc{
        "naw", 1,
        [](Interpreter&, const std::vector<Value>& args, int) -> Value {
            return Value(args[0].type_name());
        }
    }));

    globals_->set("naw3", globals_->get("naw", 0));
    globals_->set("raqm", std::make_shared<NativeFunc>(NativeFunc{
        "raqm", 1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (args[0].is_number()) return args[0];
            if (args[0].is_bool()) return Value(std::get<bool>(args[0].data) ? 1.0 : 0.0);
            if (args[0].is_string()) {
                try { return Value(std::stod(std::get<std::string>(args[0].data))); }
                catch (...) { throw RuntimeError("Ma ymknch n7awlo had nas l raqm", line); }
            }
            throw RuntimeError("Ma ymknch n7awlo had l-qima l raqm", line);
        }
    }));

    globals_->set("nas", std::make_shared<NativeFunc>(NativeFunc{
        "nas", 1,
        [](Interpreter&, const std::vector<Value>& args, int) -> Value {
            return Value(args[0].to_string());
        }
    }));

    globals_->set("zid", std::make_shared<NativeFunc>(NativeFunc{
        "zid", 2,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_list()) throw RuntimeError("zid() khasoha lista f l-awwel", line);
            std::get<ListPtr>(args[0].data)->push_back(args[1]);
            return Value();
        }
    }));

    globals_->set("msah", std::make_shared<NativeFunc>(NativeFunc{
        "msah", 2,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (args[0].is_list()) {
                if (!args[1].is_number()) throw RuntimeError("msah() khaso index raqm", line);
                auto& vec = *std::get<ListPtr>(args[0].data);
                long long idx = static_cast<long long>(std::get<double>(args[1].data));
                if (idx < 0) idx += static_cast<long long>(vec.size());
                if (idx < 0 || static_cast<size_t>(idx) >= vec.size()) {
                    throw RuntimeError("Index kharij l-hodod", line);
                }
                Value removed = vec[static_cast<size_t>(idx)];
                vec.erase(vec.begin() + idx);
                return removed;
            }
            if (args[0].is_dict()) {
                if (!args[1].is_string()) throw RuntimeError("msah() f daftar khaso key nas", line);
                auto& mp = *std::get<DictPtr>(args[0].data);
                const auto& key = std::get<std::string>(args[1].data);
                auto it = mp.find(key);
                if (it == mp.end()) throw RuntimeError("Key '" + key + "' ma kaynch", line);
                Value removed = it->second;
                mp.erase(it);
                return removed;
            }
            throw RuntimeError("msah() katkhdem m3a lista aw daftar", line);
        }
    }));

    globals_->set("hata", std::make_shared<NativeFunc>(NativeFunc{
        "hata", -1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (args.empty() || args.size() > 3) throw RuntimeError("hata() katakhod 1, 2 aw 3 arqam", line);
            auto as_int = [line](const Value& v) -> long long {
                if (!v.is_number()) throw RuntimeError("hata() khasoha arqam", line);
                return static_cast<long long>(std::get<double>(v.data));
            };
            long long start = 0, stop = 0, step = 1;
            if (args.size() == 1) stop = as_int(args[0]);
            else if (args.size() == 2) { start = as_int(args[0]); stop = as_int(args[1]); }
            else {
                start = as_int(args[0]); stop = as_int(args[1]); step = as_int(args[2]);
                if (step == 0) throw RuntimeError("step f hata() ma ymknch tkon 0", line);
            }
            auto list = std::make_shared<std::vector<Value>>();
            if (step > 0) for (long long i = start; i < stop; i += step) list->emplace_back(static_cast<double>(i));
            else for (long long i = start; i > stop; i += step) list->emplace_back(static_cast<double>(i));
            return Value(list);
        }
    }));

    globals_->set("jma", std::make_shared<NativeFunc>(NativeFunc{
        "jma", 1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_list()) throw RuntimeError("jma() khasoha lista dyal arqam", line);
            double sum = 0.0;
            for (const auto& v : *std::get<ListPtr>(args[0].data)) {
                if (!v.is_number()) throw RuntimeError("jma() khasoha arqam f l-lista", line);
                sum += std::get<double>(v.data);
            }
            return Value(sum);
        }
    }));

    globals_->set("sghir", std::make_shared<NativeFunc>(NativeFunc{
        "sghir", 1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_list() || std::get<ListPtr>(args[0].data)->empty()) {
                throw RuntimeError("sghir() khasoha lista 3amra", line);
            }
            const auto& vec = *std::get<ListPtr>(args[0].data);
            if (!vec[0].is_number()) throw RuntimeError("sghir() khasoha arqam", line);
            double m = std::get<double>(vec[0].data);
            for (const auto& v : vec) {
                if (!v.is_number()) throw RuntimeError("sghir() khasoha arqam", line);
                m = std::min(m, std::get<double>(v.data));
            }
            return Value(m);
        }
    }));

    globals_->set("kbir", std::make_shared<NativeFunc>(NativeFunc{
        "kbir", 1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_list() || std::get<ListPtr>(args[0].data)->empty()) {
                throw RuntimeError("kbir() khasoha lista 3amra", line);
            }
            const auto& vec = *std::get<ListPtr>(args[0].data);
            if (!vec[0].is_number()) throw RuntimeError("kbir() khasoha arqam", line);
            double m = std::get<double>(vec[0].data);
            for (const auto& v : vec) {
                if (!v.is_number()) throw RuntimeError("kbir() khasoha arqam", line);
                m = std::max(m, std::get<double>(v.data));
            }
            return Value(m);
        }
    }));

    globals_->set("qsam", std::make_shared<NativeFunc>(NativeFunc{
        "qsam", 2,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_string() || !args[1].is_string()) throw RuntimeError("qsam() khasoha jooj nosos", line);
            const auto& s = std::get<std::string>(args[0].data);
            const auto& sep = std::get<std::string>(args[1].data);
            auto out = std::make_shared<std::vector<Value>>();
            if (sep.empty()) {
                for (char c : s) out->emplace_back(std::string(1, c));
                return Value(out);
            }
            size_t start = 0, pos = 0;
            while ((pos = s.find(sep, start)) != std::string::npos) {
                out->emplace_back(s.substr(start, pos - start));
                start = pos + sep.size();
            }
            out->emplace_back(s.substr(start));
            return Value(out);
        }
    }));

    globals_->set("lasaq", std::make_shared<NativeFunc>(NativeFunc{
        "lasaq", 2,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_list() || !args[1].is_string()) throw RuntimeError("lasaq() khasoha (lista, sep)", line);
            const auto& vec = *std::get<ListPtr>(args[0].data);
            const auto& sep = std::get<std::string>(args[1].data);
            std::string out;
            for (size_t i = 0; i < vec.size(); ++i) {
                if (i > 0) out += sep;
                out += vec[i].to_string();
            }
            return Value(out);
        }
    }));

    globals_->set("baddel_nas", std::make_shared<NativeFunc>(NativeFunc{
        "baddel_nas", 3,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_string() || !args[1].is_string() || !args[2].is_string()) {
                throw RuntimeError("baddel_nas() khasoha 3 nosos", line);
            }
            std::string s = std::get<std::string>(args[0].data);
            const auto& from = std::get<std::string>(args[1].data);
            const auto& to = std::get<std::string>(args[2].data);
            if (!from.empty()) {
                size_t pos = 0;
                while ((pos = s.find(from, pos)) != std::string::npos) {
                    s.replace(pos, from.size(), to);
                    pos += to.size();
                }
            }
            return Value(s);
        }
    }));

    globals_->set("kbir_harf", std::make_shared<NativeFunc>(NativeFunc{
        "kbir_harf", 1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_string()) throw RuntimeError("kbir_harf() khasoha nas", line);
            std::string s = std::get<std::string>(args[0].data);
            for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            return Value(s);
        }
    }));

    globals_->set("sghir_harf", std::make_shared<NativeFunc>(NativeFunc{
        "sghir_harf", 1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_string()) throw RuntimeError("sghir_harf() khasoha nas", line);
            std::string s = std::get<std::string>(args[0].data);
            for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return Value(s);
        }
    }));

    globals_->set("kayn", std::make_shared<NativeFunc>(NativeFunc{
        "kayn", 2,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (args[0].is_string() && args[1].is_string()) {
                return Value(std::get<std::string>(args[0].data).find(std::get<std::string>(args[1].data)) != std::string::npos);
            }
            if (args[0].is_dict() && args[1].is_string()) {
                return Value(std::get<DictPtr>(args[0].data)->count(std::get<std::string>(args[1].data)) > 0);
            }
            if (args[0].is_list()) {
                for (const auto& el : *std::get<ListPtr>(args[0].data)) {
                    if (el.to_string() == args[1].to_string() && el.type_name() == args[1].type_name()) return Value(true);
                }
                return Value(false);
            }
            throw RuntimeError("kayn() katkhdem m3a nas, lista, aw daftar", line);
        }
    }));
}

void Interpreter::execute(const std::vector<StmtPtr>& statements, const std::string& base_dir) {
    current_dir_ = base_dir;
    for (const auto& stmt : statements) {
        exec_stmt(stmt.get());
    }
}

void Interpreter::exec_block(const std::vector<StmtPtr>& stmts, std::shared_ptr<Environment> env) {
    auto previous = env_;
    env_ = std::move(env);
    try {
        for (const auto& stmt : stmts) exec_stmt(stmt.get());
    } catch (...) {
        env_ = previous;
        throw;
    }
    env_ = previous;
}

std::vector<std::pair<std::string, Value>> Interpreter::import_bindings(
        const std::string& module_name, const std::string& alias,
        const std::vector<std::string>& items, int line,
        const std::shared_ptr<Environment>& env) {
    namespace fs = std::filesystem;
    std::vector<std::pair<std::string, Value>> bindings;
    auto bind = [&](const std::string& name, const Value& v) {
        env->set(name, v);
        bindings.emplace_back(name, v);
    };
    std::string rel_laic = module_name + ".laic";
    std::string rel = module_name + ".lai";
    std::vector<fs::path> candidates = {
        fs::path(current_dir_) / rel_laic,
        fs::path(current_dir_) / "libs" / rel_laic,
        fs::path("libs") / rel_laic,
        fs::path(current_dir_) / rel,
        fs::path(current_dir_) / "libs" / rel,
        fs::path("libs") / rel
    };
    if (!extra_libs_dir_.empty()) {
        candidates.push_back(extra_libs_dir_ + "/" + rel_laic);
        candidates.push_back(extra_libs_dir_ + "/" + rel);
    }
    if (const char* home = std::getenv("HOME")) {
        candidates.push_back(fs::path(home) / ".lailang" / "libs" / rel_laic);
        candidates.push_back(fs::path(home) / ".lailang" / "libs" / rel);
    }
    fs::path found_path;
    for (const auto& c : candidates) {
        if (fs::exists(c)) { found_path = fs::canonical(c); break; }
    }
    if (found_path.empty()) {
        std::vector<std::string> known_modules;
        std::vector<fs::path> search_dirs = {
            fs::path(current_dir_), fs::path(current_dir_) / "libs", fs::path("libs")};
        if (!extra_libs_dir_.empty()) search_dirs.push_back(extra_libs_dir_);
        if (const char* home = std::getenv("HOME"))
            search_dirs.push_back(fs::path(home) / ".lailang" / "libs");
        for (const auto& dir : search_dirs) {
            std::error_code ec;
            for (const auto& entry : fs::directory_iterator(dir, ec)) {
                std::string ext = entry.path().extension().string();
                if (ext == ".lai" || ext == ".laic")
                    known_modules.push_back(entry.path().stem().string());
            }
        }
        throw RuntimeError("Ma lqinach l-maktaba '" + rel + "'" +
                               suggest_suffix(module_name, known_modules) +
                               " (qalabna f ., ./libs, ~/.lailang/libs)",
                           line);
    }
    std::string cache_key = found_path.string();
    std::shared_ptr<LailangInstance> mod_inst;
    if (module_cache_.count(cache_key)) {
        mod_inst = std::get<std::shared_ptr<LailangInstance>>(module_cache_[cache_key].data);
    } else if (modules_loading_.count(cache_key)) {
        mod_inst = modules_loading_[cache_key];  // circular: partial module
    } else {
        std::ifstream file(found_path, std::ios::binary);
        std::ostringstream ss;
        ss << file.rdbuf();
        std::string mod_src = ss.str();
        if (laic_is_packed(mod_src)) mod_src = laic_decode(mod_src);
        Lexer lexer(mod_src);
        Parser parser(lexer.tokenize());
        auto stmts = parser.parse();
        auto mod_env = std::make_shared<Environment>(globals_);
        tracked_envs_.push_back(mod_env);
        auto mod_obj = std::make_shared<LailangClass>();
        mod_obj->name = module_name;
        mod_inst = std::make_shared<LailangInstance>();
        mod_inst->klass = mod_obj;
        modules_loading_[cache_key] = mod_inst;
        std::string prev_dir = current_dir_;
        current_dir_ = found_path.parent_path().string();
        try {
            bool ran_vm = false;
            if (use_vm_) {
                if (auto chunk = compile_program_to_bytecode(stmts)) {
                    run_bytecode_vm(*this, *chunk, {}, mod_env, 0);
                    ran_vm = true;
                }
            }
            if (!ran_vm) exec_block(stmts, mod_env);
        } catch (...) {
            current_dir_ = prev_dir;
            modules_loading_.erase(cache_key);
            throw;
        }
        current_dir_ = prev_dir;
        modules_loading_.erase(cache_key);
        imported_asts_.push_back(std::move(stmts));
        mod_inst->fields = mod_env->entries();
        module_cache_[cache_key] = Value(mod_inst);
    }
    if (!items.empty()) {
        for (const auto& item : items) {
            auto it = mod_inst->fields.find(item);
            if (it == mod_inst->fields.end()) {
                std::vector<std::string> known_items;
                for (const auto& kv : mod_inst->fields) known_items.push_back(kv.first);
                throw RuntimeError("L-3onsor '" + item + "' ma kaynch f maktabat '" +
                                       module_name + "'" +
                                       suggest_suffix(item, known_items),
                                   line);
            }
            bind(item, it->second);
        }
    } else if (!alias.empty()) {
        bind(alias, Value(mod_inst));
    } else {
        for (const auto& [k, v] : mod_inst->fields) bind(k, v);
        if (!mod_inst->fields.count(module_name)) bind(module_name, Value(mod_inst));
    }
    return bindings;
}

void Interpreter::exec_stmt(const Stmt* stmt) {
    if (auto* s = dynamic_cast<const ExprStmt*>(stmt)) {
        eval_expr(s->expr.get());
        return;
    }
    if (auto* s = dynamic_cast<const AssignStmt*>(stmt)) {
        env_->set(s->name, eval_expr(s->value.get()));
        return;
    }
    if (auto* s = dynamic_cast<const IndexAssignStmt*>(stmt)) {
        Value target = eval_expr(s->target.get());
        Value index = eval_expr(s->index.get());
        Value val = eval_expr(s->value.get());
        if (target.is_list()) {
            if (!index.is_number()) throw RuntimeError("Index dyal lista khaso ykon raqm", s->line);
            auto& vec = *std::get<ListPtr>(target.data);
            long long idx = static_cast<long long>(std::get<double>(index.data));
            if (idx < 0) idx += static_cast<long long>(vec.size());
            if (idx < 0 || static_cast<size_t>(idx) >= vec.size()) {
                throw RuntimeError("Index kharij l-hodod", s->line);
            }
            vec[static_cast<size_t>(idx)] = val;
            return;
        }
        if (target.is_dict()) {
            if (!index.is_string()) throw RuntimeError("Key dyal daftar khaso ykon nas", s->line);
            (*std::get<DictPtr>(target.data))[std::get<std::string>(index.data)] = val;
            return;
        }
        throw RuntimeError("Index assignment khaso lista aw daftar", s->line);
    }
    if (auto* s = dynamic_cast<const SetAttrStmt*>(stmt)) {
        Value obj = eval_expr(s->object.get());
        Value val = eval_expr(s->value.get());
        if (!obj.is_instance()) throw RuntimeError("Ghir kainat dyal klas li 3andhom khasa2is", s->line);
        std::get<std::shared_ptr<LailangInstance>>(obj.data)->fields[s->name] = val;
        return;
    }
    if (auto* s = dynamic_cast<const IfStmt*>(stmt)) {
        for (const auto& branch : s->branches) {
            if (eval_expr(branch.condition.get()).is_truthy()) {
                for (const auto& b_stmt : branch.body) exec_stmt(b_stmt.get());
                return;
            }
        }
        for (const auto& e_stmt : s->else_body) exec_stmt(e_stmt.get());
        return;
    }
    if (auto* s = dynamic_cast<const WhileStmt*>(stmt)) {
        while (eval_expr(s->condition.get()).is_truthy()) {
            if (stop_flag_ && stop_flag_->load()) throw RuntimeError("Twaqqaf t-tanfid mn taraf l-mosta3mil", s->line);
            try {
                for (const auto& b_stmt : s->body) exec_stmt(b_stmt.get());
            } catch (const BreakSignal&) { break; }
            catch (const ContinueSignal&) { continue; }
        }
        return;
    }
    if (auto* s = dynamic_cast<const ForStmt*>(stmt)) {
        if (auto* call = dynamic_cast<const CallExpr*>(s->iterable.get())) {
            if (auto* var = dynamic_cast<const VariableExpr*>(call->callee.get())) {
                if (var->name == "hata" && call->args.size() >= 1 && call->args.size() <= 3) {
                    double start = 0, stop = 0, step = 1;
                    if (call->args.size() == 1) {
                        Value v0 = eval_expr(call->args[0].get());
                        if (!v0.is_number()) throw RuntimeError("hata() argument khaso ykon raqm", s->line);
                        stop = std::get<double>(v0.data);
                    } else {
                        Value v0 = eval_expr(call->args[0].get());
                        Value v1 = eval_expr(call->args[1].get());
                        if (!v0.is_number() || !v1.is_number()) throw RuntimeError("hata() arguments khashom ykono arqam", s->line);
                        start = std::get<double>(v0.data);
                        stop = std::get<double>(v1.data);
                        if (call->args.size() == 3) {
                            Value v2 = eval_expr(call->args[2].get());
                            if (!v2.is_number()) throw RuntimeError("hata() step khaso ykon raqm", s->line);
                            step = std::get<double>(v2.data);
                        }
                    }
                    if (step == 0) throw RuntimeError("hata() step ma ymknch ykon 0", s->line);
                    for (double v = start; (step > 0 ? v < stop : v > stop); v += step) {
                        env_->set(s->var_name, Value(v));
                        try {
                            for (const auto& b_stmt : s->body) exec_stmt(b_stmt.get());
                        } catch (const BreakSignal&) { break; }
                        catch (const ContinueSignal&) { continue; }
                    }
                    return;
                }
            }
        }
        Value iter = eval_expr(s->iterable.get());
        if (iter.is_list()) {
            auto vec = std::get<ListPtr>(iter.data);
            for (const auto& item : *vec) {
                env_->set(s->var_name, item);
                try {
                    for (const auto& b_stmt : s->body) exec_stmt(b_stmt.get());
                } catch (const BreakSignal&) { break; }
                catch (const ContinueSignal&) { continue; }
            }
        } else if (iter.is_string()) {
            const auto& str = std::get<std::string>(iter.data);
            for (char c : str) {
                env_->set(s->var_name, Value(std::string(1, c)));
                try {
                    for (const auto& b_stmt : s->body) exec_stmt(b_stmt.get());
                } catch (const BreakSignal&) { break; }
                catch (const ContinueSignal&) { continue; }
            }
        } else if (iter.is_dict()) {
            auto mp = std::get<DictPtr>(iter.data);
            for (const auto& [k, _] : *mp) {
                env_->set(s->var_name, Value(k));
                try {
                    for (const auto& b_stmt : s->body) exec_stmt(b_stmt.get());
                } catch (const BreakSignal&) { break; }
                catch (const ContinueSignal&) { continue; }
            }
        } else {
            throw RuntimeError("Ma ymknch ndoro b 'kol' 3la had l-naw", s->line);
        }
        return;
    }
    if (auto* s = dynamic_cast<const FuncDefStmt*>(stmt)) {
        bool simple_sig = s->vararg.empty() && s->kwarg.empty();
        for (auto& d : s->defaults) if (d) simple_sig = false;
        auto fn = std::make_shared<LailangFunc>(LailangFunc{s, env_, nullptr, simple_sig ? compile_func_to_bytecode(s) : nullptr});
        env_->set(s->name, Value(fn));
        return;
    }
    if (auto* s = dynamic_cast<const ClassDefStmt*>(stmt)) {
        auto klass = std::make_shared<LailangClass>();
        klass->name = s->name;
        if (!s->parent_name.empty()) {
            Value pval = env_->get(s->parent_name, s->line);
            if (!std::holds_alternative<std::shared_ptr<LailangClass>>(pval.data)) {
                throw RuntimeError("L-ab '" + s->parent_name + "' machi klas", s->line);
            }
            klass->superclass = std::get<std::shared_ptr<LailangClass>>(pval.data);
        }
        for (const auto& m : s->methods) {
            bool simple_sig = m->vararg.empty() && m->kwarg.empty();
            for (auto& d : m->defaults) if (d) simple_sig = false;
            klass->methods[m->name] = std::make_shared<LailangFunc>(LailangFunc{m.get(), env_, nullptr, simple_sig ? compile_func_to_bytecode(m.get()) : nullptr});
        }
        env_->set(s->name, Value(klass));
        return;
    }
    if (auto* s = dynamic_cast<const TryStmt*>(stmt)) {
        try {
            for (const auto& t_stmt : s->try_body) exec_stmt(t_stmt.get());
        } catch (const RuntimeError& err) {
            if (!s->err_var.empty()) {
                env_->set(s->err_var, Value(std::string(err.what())));
            }
            for (const auto& c_stmt : s->catch_body) exec_stmt(c_stmt.get());
        }
        return;
    }
    if (auto* s = dynamic_cast<const ReturnStmt*>(stmt)) {
        Value v = s->value ? eval_expr(s->value.get()) : Value();
        throw ReturnSignal{v};
    }
    if (dynamic_cast<const BreakStmt*>(stmt)) throw BreakSignal{};
    if (dynamic_cast<const ContinueStmt*>(stmt)) throw ContinueSignal{};
    if (dynamic_cast<const PassStmt*>(stmt)) return;
    if (auto* s = dynamic_cast<const RaiseStmt*>(stmt)) {
        Value msg = eval_expr(s->message.get());
        throw RuntimeError(msg.to_string(), s->line);
    }
    if (auto* s = dynamic_cast<const ImportStmt*>(stmt)) {
        import_bindings(s->module_name, s->alias, s->items, s->line, env_);
        return;
    }
}

Value Interpreter::eval_expr(const Expr* expr) {
    if (auto* e = dynamic_cast<const LiteralExpr*>(expr)) {
        switch (e->kind) {
            case LiteralExpr::Kind::NUMBER: return Value(e->num_val);
            case LiteralExpr::Kind::STRING: return Value(e->str_val);
            case LiteralExpr::Kind::BOOL: return Value(e->bool_val);
            case LiteralExpr::Kind::NONE: return Value();
        }
    }
    if (auto* e = dynamic_cast<const VariableExpr*>(expr)) {
        return env_->get(e->name, e->line);
    }
    if (auto* e = dynamic_cast<const ListExpr*>(expr)) {
        auto list = std::make_shared<std::vector<Value>>();
        for (const auto& el : e->elements) list->push_back(eval_expr(el.get()));
        return Value(list);
    }
    if (auto* e = dynamic_cast<const DictExpr*>(expr)) {
        auto dict = std::make_shared<std::unordered_map<std::string, Value>>();
        for (const auto& [k_expr, v_expr] : e->entries) {
            Value k = eval_expr(k_expr.get());
            if (!k.is_string()) throw RuntimeError("Key f daftar khaso ykon nas", e->line);
            (*dict)[std::get<std::string>(k.data)] = eval_expr(v_expr.get());
        }
        return Value(dict);
    }
    if (auto* e = dynamic_cast<const IndexExpr*>(expr)) {
        Value target = eval_expr(e->target.get());
        Value index = eval_expr(e->index.get());
        if (target.is_list()) {
            if (!index.is_number()) throw RuntimeError("Index khaso ykon raqm", e->line);
            const auto& vec = *std::get<ListPtr>(target.data);
            long long idx = static_cast<long long>(std::get<double>(index.data));
            if (idx < 0) idx += static_cast<long long>(vec.size());
            if (idx < 0 || static_cast<size_t>(idx) >= vec.size()) {
                throw RuntimeError("Index kharij l-hodod", e->line);
            }
            return vec[static_cast<size_t>(idx)];
        }
        if (target.is_dict()) {
            if (!index.is_string()) throw RuntimeError("Key f daftar khaso ykon nas", e->line);
            const auto& mp = *std::get<DictPtr>(target.data);
            const auto& key = std::get<std::string>(index.data);
            auto it = mp.find(key);
            if (it == mp.end()) throw RuntimeError("Key '" + key + "' ma kaynch f daftar", e->line);
            return it->second;
        }
        if (target.is_string()) {
            if (!index.is_number()) throw RuntimeError("Index khaso ykon raqm", e->line);
            const auto& str = std::get<std::string>(target.data);
            long long idx = static_cast<long long>(std::get<double>(index.data));
            if (idx < 0) idx += static_cast<long long>(str.size());
            if (idx < 0 || static_cast<size_t>(idx) >= str.size()) {
                throw RuntimeError("Index kharij l-hodod", e->line);
            }
            return Value(std::string(1, str[static_cast<size_t>(idx)]));
        }
        throw RuntimeError("Ma ymknch t-indexi had l-naw", e->line);
    }
    if (auto* e = dynamic_cast<const GetAttrExpr*>(expr)) {
        Value obj = eval_expr(e->object.get());
        if (!obj.is_instance()) throw RuntimeError("Ghir kainat dyal klas li 3andhom khasa2is", e->line);
        auto inst = std::get<std::shared_ptr<LailangInstance>>(obj.data);
        auto fit = inst->fields.find(e->name);
        if (fit != inst->fields.end()) return fit->second;
        for (auto cur = inst->klass; cur != nullptr; cur = cur->superclass) {
            auto mit = cur->methods.find(e->name);
            if (mit != cur->methods.end()) {
                auto bound = std::make_shared<LailangFunc>(*mit->second);
                bound->bound_self = std::make_shared<Value>(obj);
                return Value(bound);
            }
        }
        std::vector<std::string> known_attrs;
        for (const auto& kv : inst->fields) known_attrs.push_back(kv.first);
        for (auto cur = inst->klass; cur != nullptr; cur = cur->superclass)
            for (const auto& kv : cur->methods) known_attrs.push_back(kv.first);
        throw RuntimeError("Khasia '" + e->name + "' ma kaynach f '" + inst->klass->name + "'" +
                               suggest_suffix(e->name, known_attrs),
                           e->line);
    }
    if (auto* e = dynamic_cast<const UnaryExpr*>(expr)) {
        Value right = eval_expr(e->right.get());
        if (e->op == TokenType::MINUS) {
            if (!right.is_number()) throw RuntimeError("'-' khaso raqm", e->line);
            return Value(-std::get<double>(right.data));
        }
        if (e->op == TokenType::KW_MACHI) return Value(!right.is_truthy());
    }
    if (auto* e = dynamic_cast<const BinaryExpr*>(expr)) {
        if (e->op == TokenType::KW_AW) {
            Value left = eval_expr(e->left.get());
            return left.is_truthy() ? left : eval_expr(e->right.get());
        }
        if (e->op == TokenType::KW_W) {
            Value left = eval_expr(e->left.get());
            return !left.is_truthy() ? left : eval_expr(e->right.get());
        }
        Value left = eval_expr(e->left.get());
        Value right = eval_expr(e->right.get());
        switch (e->op) {
            case TokenType::PLUS:
                if (left.is_number() && right.is_number()) return Value(std::get<double>(left.data) + std::get<double>(right.data));
                if (left.is_string() && right.is_string()) return Value(std::get<std::string>(left.data) + std::get<std::string>(right.data));
                throw RuntimeError("'+' khaso jooj arqam aw jooj nosos", e->line);
            case TokenType::MINUS:
                if (left.is_number() && right.is_number()) return Value(std::get<double>(left.data) - std::get<double>(right.data));
                throw RuntimeError("'-' khaso arqam", e->line);
            case TokenType::STAR:
                if (left.is_number() && right.is_number()) return Value(std::get<double>(left.data) * std::get<double>(right.data));
                throw RuntimeError("'*' khaso arqam", e->line);
            case TokenType::SLASH:
                if (left.is_number() && right.is_number()) {
                    double r = std::get<double>(right.data);
                    if (r == 0.0) throw RuntimeError("Ma ymknch tqsem 3la 0", e->line);
                    return Value(std::get<double>(left.data) / r);
                }
                throw RuntimeError("'/' khaso arqam", e->line);
            case TokenType::PERCENT:
                if (left.is_number() && right.is_number()) {
                    long long r = static_cast<long long>(std::get<double>(right.data));
                    if (r == 0) throw RuntimeError("Ma ymknch tqsem 3la 0", e->line);
                    return Value(static_cast<double>(static_cast<long long>(std::get<double>(left.data)) % r));
                }
                throw RuntimeError("'%' khaso arqam", e->line);
            case TokenType::EQ:
                return Value(deep_equal(left, right));
            case TokenType::NEQ:
                return Value(!deep_equal(left, right));
            case TokenType::LT:
                if (left.is_number() && right.is_number()) return Value(std::get<double>(left.data) < std::get<double>(right.data));
                throw RuntimeError("'<' khaso arqam", e->line);
            case TokenType::LTE:
                if (left.is_number() && right.is_number()) return Value(std::get<double>(left.data) <= std::get<double>(right.data));
                throw RuntimeError("'<=' khaso arqam", e->line);
            case TokenType::GT:
                if (left.is_number() && right.is_number()) return Value(std::get<double>(left.data) > std::get<double>(right.data));
                throw RuntimeError("'>' khaso arqam", e->line);
            case TokenType::GTE:
                if (left.is_number() && right.is_number()) return Value(std::get<double>(left.data) >= std::get<double>(right.data));
                throw RuntimeError("'>=' khaso arqam", e->line);
            default: break;
        }
    }
    if (auto* e = dynamic_cast<const CallExpr*>(expr)) {
        Value callee = eval_expr(e->callee.get());
        std::vector<Value> args;
        for (const auto& a : e->args) args.push_back(eval_expr(a.get()));
        std::vector<std::pair<std::string, Value>> kwargs;
        for (const auto& kv : e->kwargs) kwargs.emplace_back(kv.first, eval_expr(kv.second.get()));
        return call_value(callee, args, e->line, kwargs);
    }
    return Value();
}

Value Interpreter::call_value(const Value& callee, const std::vector<Value>& args, int line,
                              const std::vector<std::pair<std::string, Value>>& kwargs) {
    if (std::holds_alternative<std::shared_ptr<NativeFunc>>(callee.data)) {
        auto nf = std::get<std::shared_ptr<NativeFunc>>(callee.data);
        if (nf->arity >= 0 && static_cast<int>(args.size()) != nf->arity) {
            throw RuntimeError(nf->name + "() katakhod " + std::to_string(nf->arity) + " arguments", line);
        }
        return nf->fn(*this, args, line);
    }
    if (std::holds_alternative<std::shared_ptr<LailangClass>>(callee.data)) {
        auto klass = std::get<std::shared_ptr<LailangClass>>(callee.data);
        auto inst = std::make_shared<LailangInstance>();
        inst->klass = klass;
        Value inst_val(inst);
        std::shared_ptr<LailangFunc> init_fn;
        for (auto cur = klass; cur != nullptr; cur = cur->superclass) {
            auto init_it = cur->methods.find("init");
            if (init_it != cur->methods.end()) { init_fn = init_it->second; break; }
        }
        if (init_fn) {
            auto bound_init = std::make_shared<LailangFunc>(*init_fn);
            bound_init->bound_self = std::make_shared<Value>(inst_val);
            call_value(Value(bound_init), args, line, kwargs);
        } else if (!args.empty()) {
            throw RuntimeError(klass->name + "() ma katakhodch arguments bla init()", line);
        }
        return inst_val;
    }
    if (std::holds_alternative<std::shared_ptr<LailangFunc>>(callee.data)) {
        if (recursion_depth_ >= kMaxRecursionDepth) {
            throw RuntimeError("Tjawzti l-had l-aqsa dyal t-tikrar (Recursion limit)", line);
        }
        auto lf = std::get<std::shared_ptr<LailangFunc>>(callee.data);
        std::vector<Value> full_args;
        if (lf->bound_self) full_args.push_back(*lf->bound_self);
        full_args.insert(full_args.end(), args.begin(), args.end());

        // Bind positional / defaults / *args / **kwargs
        const auto* decl = lf->decl;
        std::vector<Value> bound(decl->params.size());
        std::vector<bool> filled(decl->params.size(), false);
        std::vector<Value> extra_pos;
        for (size_t i = 0; i < full_args.size(); ++i) {
            if (i < decl->params.size()) { bound[i] = full_args[i]; filled[i] = true; }
            else extra_pos.push_back(full_args[i]);
        }
        if (!extra_pos.empty() && decl->vararg.empty()) {
            throw RuntimeError(decl->name + "() katakhod " + std::to_string(decl->params.size()) + " arguments", line);
        }
        auto extra_kw = std::make_shared<std::unordered_map<std::string, Value>>();
        for (const auto& kv : kwargs) {
            bool matched = false;
            for (size_t i = 0; i < decl->params.size(); ++i) {
                if (decl->params[i] == kv.first) {
                    if (filled[i]) throw RuntimeError(decl->name + "(): argument '" + kv.first + "' t3ta joj marrat", line);
                    bound[i] = kv.second; filled[i] = true; matched = true; break;
                }
            }
            if (!matched) {
                if (decl->kwarg.empty())
                    throw RuntimeError(decl->name + "(): argument machi m3rof '" + kv.first + "'", line);
                (*extra_kw)[kv.first] = kv.second;
            }
        }
        // defaults evaluated in closure env
        {
            auto saved = env_;
            env_ = lf->closure;
            try {
                for (size_t i = 0; i < decl->params.size(); ++i) {
                    if (!filled[i]) {
                        if (i < decl->defaults.size() && decl->defaults[i]) {
                            bound[i] = eval_expr(decl->defaults[i].get()); filled[i] = true;
                        } else {
                            env_ = saved;
                            throw RuntimeError(decl->name + "(): khas argument '" + decl->params[i] + "'", line);
                        }
                    }
                }
            } catch (...) { env_ = saved; throw; }
            env_ = saved;
        }
        full_args = bound;
        if (lf->bytecode) {
            recursion_depth_++;
            try {
                Value res = run_bytecode_vm(*this, *lf->bytecode, full_args, lf->closure, line);
                recursion_depth_--;
                return res;
            } catch (...) {
                recursion_depth_--;
                throw;
            }
        }
        auto fn_env = std::make_shared<Environment>(lf->closure);
        tracked_envs_.push_back(fn_env);
        for (size_t i = 0; i < full_args.size(); ++i) {
            fn_env->set(lf->decl->params[i], full_args[i]);
        }
        if (!lf->decl->vararg.empty())
            fn_env->set(lf->decl->vararg, Value(std::make_shared<std::vector<Value>>(extra_pos)));
        if (!lf->decl->kwarg.empty())
            fn_env->set(lf->decl->kwarg, Value(extra_kw));
        recursion_depth_++;
        try {
            exec_block(lf->decl->body, fn_env);
        } catch (const ReturnSignal& ret) {
            recursion_depth_--;
            return ret.val;
        } catch (...) {
            recursion_depth_--;
            throw;
        }
        recursion_depth_--;
        return Value();
    }
    throw RuntimeError("Had l-qima machi wadifa aw klas", line);
}


Value Interpreter::invoke_callback(const Value& callee, const std::vector<Value>& args, int line) {
    return call_value(callee, args, line);
}

}  // namespace lailang