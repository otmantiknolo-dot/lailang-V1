#pragma once
#include "ast.hpp"
#include "suggest.hpp"
#include "value.hpp"
#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <atomic>
#include <functional>
#include <vector>

namespace lailang {

class RuntimeError : public std::runtime_error {
public:
    int line;
    std::vector<std::string> trace;
    RuntimeError(const std::string& msg, int line)
        : std::runtime_error(msg), line(line) {}
};

class Environment : public std::enable_shared_from_this<Environment> {
public:
    explicit Environment(std::shared_ptr<Environment> parent = nullptr)
        : parent_(std::move(parent)) {
        if (parent_) locals_.reserve(8);
    }

    void set(const std::string& name, const Value& val) {
        if (!parent_ || use_map_) {
            values_[name] = val;
            return;
        }
        for (auto& kv : locals_) {
            if (kv.first == name) {
                kv.second = val;
                return;
            }
        }
        if (locals_.size() >= 24) {
            for (auto& kv : locals_) values_[std::move(kv.first)] = std::move(kv.second);
            locals_.clear();
            use_map_ = true;
            values_[name] = val;
            return;
        }
        locals_.emplace_back(name, val);
    }

    Value get(const std::string& name, int line) const {
        std::vector<std::string> known;
        for (const Environment* env = this; env; env = env->parent_.get()) {
            if (!env->parent_ || env->use_map_) {
                auto it = env->values_.find(name);
                if (it != env->values_.end()) return it->second;
                for (const auto& kv : env->values_) known.push_back(kv.first);
            } else {
                for (const auto& kv : env->locals_) {
                    if (kv.first == name) return kv.second;
                    known.push_back(kv.first);
                }
            }
        }
        throw RuntimeError("Motaghayir '" + name + "' ma m3rrafch" +
                               suggest_suffix(name, known),
                           line);
    }

    std::unordered_map<std::string, Value> entries() const {
        if (!parent_ || use_map_) return values_;
        std::unordered_map<std::string, Value> out;
        for (const auto& kv : locals_) out[kv.first] = kv.second;
        return out;
    }

    void clear() {
        values_.clear();
        locals_.clear();
        parent_.reset();
    }

private:
    std::shared_ptr<Environment> parent_;
    std::unordered_map<std::string, Value> values_;
    std::vector<std::pair<std::string, Value>> locals_;
    bool use_map_ = false;
};

class Interpreter {
public:
    Interpreter();
    ~Interpreter();
    using OutputCallback = std::function<void(const std::string&)>;
    using InputCallback = std::function<std::string()>;

    void set_output_callback(OutputCallback cb) { output_cb_ = std::move(cb); }
    void set_input_callback(InputCallback cb) { input_cb_ = std::move(cb); }
    void set_stop_flag(std::atomic<bool>* flag) { stop_flag_ = flag; }
    void set_extra_libs_dir(const std::string& dir) { extra_libs_dir_ = dir; }

    void execute(const std::vector<StmtPtr>& statements, const std::string& base_dir = ".");
    // Bytecode VM is the default execution path; --no-vm turns it off.
    // Modules imported with jib run on the VM too when this is on.
    void set_use_vm(bool v) { use_vm_ = v; }
    bool use_vm() const { return use_vm_; }
    void set_current_dir(const std::string& dir) { current_dir_ = dir; }
    // Resolve + load a module (jib), bind names into `env` exactly like the
    // interpreter's ImportStmt, and return the bindings made. Shared by the
    // tree-walk interpreter and the VM's OP_IMPORT so both agree on search
    // paths, caching, circular imports and Darija error suggestions.
    std::vector<std::pair<std::string, Value>> import_bindings(
        const std::string& module_name, const std::string& alias,
        const std::vector<std::string>& items, int line,
        const std::shared_ptr<Environment>& env);
    Value invoke_callback(const Value& callee, const std::vector<Value>& args, int line);

private:
    static constexpr int kMaxRecursionDepth = 500;
    int recursion_depth_ = 0;
    std::shared_ptr<Environment> globals_;
    std::shared_ptr<Environment> env_;
    std::vector<std::weak_ptr<Environment>> tracked_envs_;
    std::string current_dir_ = ".";
    std::vector<std::vector<StmtPtr>> imported_asts_;
    std::unordered_map<std::string, Value> module_cache_;
    // Modules currently being loaded (circular imports): path -> instance
    // whose fields are refreshed as loading progresses, so a cycle gets a
    // partially-initialised module instead of infinite recursion.
    std::unordered_map<std::string, std::shared_ptr<LailangInstance>> modules_loading_;
    bool use_vm_ = true;
    OutputCallback output_cb_;
    InputCallback input_cb_;
    std::atomic<bool>* stop_flag_ = nullptr;
    std::string extra_libs_dir_;

    void emit_output(const std::string& text) const;
    std::string read_input() const;

    struct ReturnSignal { Value val; };
    struct BreakSignal {};
    struct ContinueSignal {};

    void register_builtins();
    void exec_block(const std::vector<StmtPtr>& stmts, std::shared_ptr<Environment> env);
    void exec_stmt(const Stmt* stmt);
    Value eval_expr(const Expr* expr);
public:
    void set_global(const std::string& name, const Value& val) { globals_->set(name, val); }
    const std::shared_ptr<Environment>& globals() const { return globals_; }
    Value call_value(const Value& callee, const std::vector<Value>& args, int line,
                     const std::vector<std::pair<std::string, Value>>& kwargs = {});
private:
};

}  // namespace lailang
