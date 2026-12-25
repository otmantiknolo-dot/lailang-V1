#pragma once
#include "ast.hpp"
#include "value.hpp"
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace lailang {

class Interpreter;
class Environment;

// Bytecode VM. Two entry points:
//  - compile_func_to_bytecode: one function body. Returns nullptr when the
//    body uses a construct the VM does not support; the interpreter then
//    tree-walks that function instead (correct, just slower). This is also
//    how function bodies run in the default (non --vm) mode.
//  - compile_program_to_bytecode: a whole top-level program (for --vm).
//    Returns nullptr and fills *error (reason + line) when the program uses
//    an unsupported construct, so the CLI can fail with a clear message
//    suggesting the interpreter instead of crashing or mis-running.
//    Functions/classes defined at top level are compiled into the chunk;
//    a function whose body is unsupported keeps a null bytecode pointer and
//    is tree-walked when called, so results stay correct.
//
// Lifetime: chunks hold raw pointers to FuncDefStmt/ClassDefStmt nodes.
// The AST that produced a chunk must outlive every Value created from it
// (true for the interpreter's imported_asts_ and for a CLI run).
enum class OpCode : uint8_t {
    OP_CONST, OP_NONE, OP_TRUE, OP_FALSE, OP_POP,
    OP_LOAD_LOCAL, OP_STORE_LOCAL, OP_LOAD_GLOBAL,
    OP_BUILD_LIST, OP_BUILD_DICT, OP_INDEX_GET, OP_INDEX_SET,
    OP_GET_ATTR, OP_SET_ATTR,
    OP_ADD, OP_SUB, OP_MUL, OP_DIV, OP_MOD, OP_NEG, OP_NOT,
    OP_EQ, OP_NEQ, OP_LT, OP_LTE, OP_GT, OP_GTE,
    OP_JMP, OP_JMP_IF_FALSE, OP_JMP_IF_TRUE_PEEK, OP_JMP_IF_FALSE_PEEK,
    OP_FOR_HATA_INIT, OP_FOR_HATA_STEP,  // legacy 1-arg hata (unused now)
    OP_CALL, OP_RETURN,
    // Added for whole-program (--vm) execution and semantic parity:
    OP_DUP,             // duplicate stack top
    OP_STORE_GLOBAL,    // u16 name; pop into closure env
    OP_MAKE_FUNCTION,   // u16 index into chunk->functions
    OP_MAKE_CLASS,      // u16 index into chunk->classes
    OP_RAISE,           // pop message, throw RuntimeError
    OP_FOR_RANGE_INIT,  // u16 var,cur,limit,step,name|0xFFFF; i32 exit off
                        // stack: start, stop, step (step on top)
    OP_FOR_RANGE_STEP,  // u16 var,cur,limit,step,name|0xFFFF; i32 loop off
    OP_FOR_ITER_INIT,   // u16 iter_temp, idx_temp; pop iterable
    OP_FOR_ITER_NEXT,   // u16 var, iter_temp, idx_temp, name|0xFFFF; i32 exit off
    OP_SETUP_TRY,       // u16 err_slot|0xFFFF; u16 err_name|0xFFFF; i32 handler off
    OP_POP_TRY,
    OP_IMPORT           // u16 module, u16 alias|0xFFFF, u16 item count,
                        // then item count * u16 item names (jib / mn..jib)
};
// Operand notes:
//  OP_LOAD_LOCAL: u16 slot, u16 name. If the slot was never stored to in
//    this activation, the name is looked up in the closure env instead.
//    That mirrors the interpreter, where reading a not-yet-assigned local
//    falls through to the enclosing scope (e.g. a global of the same name).
//  OP_CALL: u8 argc, u8 kwargc, then kwargc * u16 kwarg name indices.
//    Stack: callee, positional args..., kwarg values...

struct BytecodeChunk {
    std::string func_name;
    uint16_t num_locals = 0;
    std::vector<uint8_t> code;
    std::vector<int> lines;
    std::vector<Value> constants;
    std::vector<std::string> names;

    struct NestedFunc {
        const FuncDefStmt* decl = nullptr;
        std::shared_ptr<BytecodeChunk> chunk;  // null => tree-walk on call
    };
    struct NestedClass {
        const ClassDefStmt* decl = nullptr;
        std::vector<NestedFunc> methods;
    };
    std::vector<NestedFunc> functions;
    std::vector<NestedClass> classes;
    // Module-level chunks only: (slot, name) of top-level variables.
    // They live in locals for speed and are synced into the globals env
    // before any call, class creation, or return, so functions reading
    // globals always see current values.
    std::vector<std::pair<uint16_t, std::string>> module_vars;
};

std::shared_ptr<BytecodeChunk> compile_func_to_bytecode(const FuncDefStmt* fn);

// Compile a top-level program. On failure returns nullptr and, when error
// is non-null, stores a human-readable reason (with line) in *error.
std::shared_ptr<BytecodeChunk> compile_program_to_bytecode(
    const std::vector<StmtPtr>& stmts, std::string* error = nullptr,
    int* error_line = nullptr);

Value run_bytecode_vm(Interpreter& interp, const BytecodeChunk& chunk,
                      const std::vector<Value>& args,
                      const std::shared_ptr<Environment>& closure, int call_line);

}  // namespace lailang
