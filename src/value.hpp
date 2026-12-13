#pragma once
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

namespace lailang {

struct Value;
class Interpreter;
struct FuncDefStmt;
class Environment;
struct BytecodeChunk;

using ListPtr = std::shared_ptr<std::vector<Value>>;
using DictPtr = std::shared_ptr<std::unordered_map<std::string, Value>>;

struct LailangFunc {
    const FuncDefStmt* decl = nullptr;
    std::shared_ptr<Environment> closure;
    std::shared_ptr<Value> bound_self;  // non-null when bound method
    std::shared_ptr<BytecodeChunk> bytecode;
};

struct NativeFunc {
    std::string name;
    int arity;
    std::function<Value(Interpreter&, const std::vector<Value>&, int)> fn;
};

struct LailangClass {
    std::string name;
    std::shared_ptr<LailangClass> superclass;
    std::unordered_map<std::string, std::shared_ptr<LailangFunc>> methods;
};

struct LailangInstance {
    std::shared_ptr<LailangClass> klass;
    std::unordered_map<std::string, Value> fields;
};

struct Value {
    using Variant = std::variant<
        std::monostate,
        bool,
        double,
        std::string,
        ListPtr,
        DictPtr,
        std::shared_ptr<LailangFunc>,
        std::shared_ptr<NativeFunc>,
        std::shared_ptr<LailangClass>,
        std::shared_ptr<LailangInstance>
    >;

    Variant data;

    Value() : data(std::monostate{}) {}
    Value(bool b) : data(b) {}
    Value(double d) : data(d) {}
    Value(int i) : data(static_cast<double>(i)) {}
    Value(std::string s) : data(std::move(s)) {}
    Value(ListPtr l) : data(std::move(l)) {}
    Value(DictPtr d) : data(std::move(d)) {}
    Value(std::shared_ptr<LailangFunc> f) : data(std::move(f)) {}
    Value(std::shared_ptr<NativeFunc> f) : data(std::move(f)) {}
    Value(std::shared_ptr<LailangClass> c) : data(std::move(c)) {}
    Value(std::shared_ptr<LailangInstance> i) : data(std::move(i)) {}

    bool is_none() const { return std::holds_alternative<std::monostate>(data); }
    bool is_bool() const { return std::holds_alternative<bool>(data); }
    bool is_number() const { return std::holds_alternative<double>(data); }
    bool is_string() const { return std::holds_alternative<std::string>(data); }
    bool is_list() const { return std::holds_alternative<ListPtr>(data); }
    bool is_dict() const { return std::holds_alternative<DictPtr>(data); }
    bool is_instance() const { return std::holds_alternative<std::shared_ptr<LailangInstance>>(data); }

    bool is_truthy() const;
    std::string to_string() const;
    std::string type_name() const;
};

}  // namespace lailang
