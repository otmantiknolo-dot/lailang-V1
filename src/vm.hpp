#pragma once
#include "ast.hpp"
#include "value.hpp"
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace lailang {

class Interpreter;
class Environment;

enum class OpCode : uint8_t {
    OP_CONST, OP_NONE, OP_TRUE, OP_FALSE, OP_POP,
    OP_LOAD_LOCAL, OP_STORE_LOCAL, OP_LOAD_GLOBAL,
    OP_BUILD_LIST, OP_BUILD_DICT, OP_INDEX_GET, OP_INDEX_SET,
    OP_GET_ATTR, OP_SET_ATTR,
    OP_ADD, OP_SUB, OP_MUL, OP_DIV, OP_MOD, OP_NEG, OP_NOT,
    OP_EQ, OP_NEQ, OP_LT, OP_LTE, OP_GT, OP_GTE,
    OP_JMP, OP_JMP_IF_FALSE, OP_JMP_IF_TRUE_PEEK, OP_JMP_IF_FALSE_PEEK,
    OP_FOR_HATA_INIT, OP_FOR_HATA_STEP,
    OP_CALL, OP_RETURN
};

struct BytecodeChunk {
    std::string func_name;
    uint16_t num_locals = 0;
    std::vector<uint8_t> code;
    std::vector<int> lines;
    std::vector<Value> constants;
    std::vector<std::string> names;
};

std::shared_ptr<BytecodeChunk> compile_func_to_bytecode(const FuncDefStmt* fn);
Value run_bytecode_vm(Interpreter& interp, const BytecodeChunk& chunk,
                      const std::vector<Value>& args,
                      const std::shared_ptr<Environment>& closure, int call_line);

}  // namespace lailang
