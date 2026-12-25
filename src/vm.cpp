#include "vm.hpp"
#include "interpreter.hpp"
#include <array>
#include <cmath>
#include <limits>
#include <unordered_map>
#include <utility>

namespace lailang {
namespace {

constexpr uint16_t kNoName = 0xFFFF;

// Mirrors Interpreter's deep_equal so == / != agree between VM and tree-walk.
bool deep_equal(const Value& a, const Value& b, int depth = 0) {
    if (depth > 32) return false;
    if (a.is_none() && b.is_none()) return true;
    if (a.is_number() && b.is_number())
        return std::get<double>(a.data) == std::get<double>(b.data);
    if (a.is_string() && b.is_string())
        return std::get<std::string>(a.data) == std::get<std::string>(b.data);
    if (a.is_bool() && b.is_bool())
        return std::get<bool>(a.data) == std::get<bool>(b.data);
    if (a.is_list() && b.is_list()) {
        const auto& la = *std::get<ListPtr>(a.data);
        const auto& lb = *std::get<ListPtr>(b.data);
        if (la.size() != lb.size()) return false;
        for (size_t i = 0; i < la.size(); ++i)
            if (!deep_equal(la[i], lb[i], depth + 1)) return false;
        return true;
    }
    if (a.is_dict() && b.is_dict()) {
        const auto& da = *std::get<DictPtr>(a.data);
        const auto& db = *std::get<DictPtr>(b.data);
        if (da.size() != db.size()) return false;
        for (const auto& kv : da) {
            auto it = db.find(kv.first);
            if (it == db.end() || !deep_equal(kv.second, it->second, depth + 1))
                return false;
        }
        return true;
    }
    return false;
}

class BytecodeCompiler {
public:
    std::shared_ptr<BytecodeChunk> chunk;
    std::unordered_map<std::string, uint16_t> locals_map, names_map;
    bool supported = true;
    bool module_level = false;  // top-level program chunk (allows dir/klas)
    std::string unsupported_reason;
    int unsupported_line = 0;
    int try_depth = 0;

    struct LoopContext {
        std::vector<size_t> break_jumps, continue_jumps;
        int try_depth_at_loop = 0;
    };
    std::vector<LoopContext> loops;

    explicit BytecodeCompiler(const std::string& name, bool module = false)
        : module_level(module) {
        chunk = std::make_shared<BytecodeChunk>();
        chunk->func_name = name;
    }

    void fail(const std::string& reason, int line) {
        if (supported) {  // keep the first reason
            unsupported_reason = reason;
            unsupported_line = line;
        }
        supported = false;
    }

    uint16_t get_or_add_local(const std::string& name, int line) {
        auto it = locals_map.find(name);
        if (it != locals_map.end()) return it->second;
        if (chunk->num_locals == kNoName) { fail("bzaf dyal motaghayirat", line); return 0; }
        uint16_t slot = chunk->num_locals++;
        locals_map[name] = slot;
        return slot;
    }
    uint16_t alloc_temp_local(int line) {
        if (chunk->num_locals == kNoName) { fail("bzaf dyal motaghayirat", line); return 0; }
        return chunk->num_locals++;
    }
    uint16_t add_const(const Value& v, int line) {
        if (chunk->constants.size() >= kNoName) { fail("bzaf dyal qiyam tabita", line); return 0; }
        chunk->constants.push_back(v);
        return static_cast<uint16_t>(chunk->constants.size() - 1);
    }
    uint16_t add_name(const std::string& s, int line) {
        auto it = names_map.find(s);
        if (it != names_map.end()) return it->second;
        if (chunk->names.size() >= kNoName) { fail("bzaf dyal smiyat", line); return 0; }
        uint16_t idx = static_cast<uint16_t>(chunk->names.size());
        chunk->names.push_back(s);
        names_map[s] = idx;
        return idx;
    }
    // Record a top-level variable for sync into globals at call/return.
    void register_module_var(const std::string& name, int line) {
        if (!module_level) return;
        uint16_t slot = get_or_add_local(name, line);
        for (const auto& mv : chunk->module_vars)
            if (mv.first == slot) return;
        chunk->module_vars.emplace_back(slot, name);
    }

    void emit_u8(uint8_t b, int line) { chunk->code.push_back(b); chunk->lines.push_back(line); }
    void emit_op(OpCode op, int line) { emit_u8(static_cast<uint8_t>(op), line); }
    void emit_u16(uint16_t v, int line) { emit_u8(v & 0xFF, line); emit_u8((v >> 8) & 0xFF, line); }
    void emit_i32(int32_t v, int line) {
        uint32_t u = static_cast<uint32_t>(v);
        emit_u8(u & 0xFF, line); emit_u8((u >> 8) & 0xFF, line);
        emit_u8((u >> 16) & 0xFF, line); emit_u8((u >> 24) & 0xFF, line);
    }
    size_t emit_jump(OpCode op, int line) { emit_op(op, line); size_t p = chunk->code.size(); emit_i32(0, line); return p; }
    void patch_jump_to(size_t pos, size_t target) {
        uint32_t u = static_cast<uint32_t>(static_cast<int32_t>(target) - static_cast<int32_t>(pos + 4));
        chunk->code[pos] = u & 0xFF; chunk->code[pos + 1] = (u >> 8) & 0xFF;
        chunk->code[pos + 2] = (u >> 16) & 0xFF; chunk->code[pos + 3] = (u >> 24) & 0xFF;
    }
    void patch_jump(size_t pos) { patch_jump_to(pos, chunk->code.size()); }

    // Store stack top into a named variable (local slot + globals if module).
    void emit_store_var(const std::string& name, int line) {
        register_module_var(name, line);
        emit_op(OpCode::OP_STORE_LOCAL, line);
        emit_u16(get_or_add_local(name, line), line);
    }

    void compile_expr(const Expr* expr) {
        if (!supported || !expr) return;
        if (auto* e = dynamic_cast<const LiteralExpr*>(expr)) {
            if (e->kind == LiteralExpr::Kind::NUMBER) { emit_op(OpCode::OP_CONST, e->line); emit_u16(add_const(Value(e->num_val), e->line), e->line); }
            else if (e->kind == LiteralExpr::Kind::STRING) { emit_op(OpCode::OP_CONST, e->line); emit_u16(add_const(Value(e->str_val), e->line), e->line); }
            else if (e->kind == LiteralExpr::Kind::BOOL) emit_op(e->bool_val ? OpCode::OP_TRUE : OpCode::OP_FALSE, e->line);
            else emit_op(OpCode::OP_NONE, e->line);
            return;
        }
        if (auto* e = dynamic_cast<const VariableExpr*>(expr)) {
            auto it = locals_map.find(e->name);
            if (it != locals_map.end()) {
                emit_op(OpCode::OP_LOAD_LOCAL, e->line);
                emit_u16(it->second, e->line);
                emit_u16(add_name(e->name, e->line), e->line);  // closure fallback
            } else {
                emit_op(OpCode::OP_LOAD_GLOBAL, e->line);
                emit_u16(add_name(e->name, e->line), e->line);
            }
            return;
        }
        if (auto* e = dynamic_cast<const ListExpr*>(expr)) {
            if (e->elements.size() >= kNoName) { fail("lista twila bzaf", e->line); return; }
            for (const auto& el : e->elements) compile_expr(el.get());
            emit_op(OpCode::OP_BUILD_LIST, e->line);
            emit_u16(static_cast<uint16_t>(e->elements.size()), e->line);
            return;
        }
        if (auto* e = dynamic_cast<const DictExpr*>(expr)) {
            if (e->entries.size() >= kNoName) { fail("daftar kbir bzaf", e->line); return; }
            for (const auto& [k, v] : e->entries) { compile_expr(k.get()); compile_expr(v.get()); }
            emit_op(OpCode::OP_BUILD_DICT, e->line);
            emit_u16(static_cast<uint16_t>(e->entries.size()), e->line);
            return;
        }
        if (auto* e = dynamic_cast<const IndexExpr*>(expr)) {
            compile_expr(e->target.get()); compile_expr(e->index.get());
            emit_op(OpCode::OP_INDEX_GET, e->line); return;
        }
        if (auto* e = dynamic_cast<const GetAttrExpr*>(expr)) {
            compile_expr(e->object.get());
            emit_op(OpCode::OP_GET_ATTR, e->line);
            emit_u16(add_name(e->name, e->line), e->line); return;
        }
        if (auto* e = dynamic_cast<const UnaryExpr*>(expr)) {
            compile_expr(e->right.get());
            if (e->op == TokenType::MINUS) emit_op(OpCode::OP_NEG, e->line);
            else if (e->op == TokenType::KW_MACHI) emit_op(OpCode::OP_NOT, e->line);
            else fail("3amaliya ohadiya ma mde3omach f VM", e->line);
            return;
        }
        if (auto* e = dynamic_cast<const BinaryExpr*>(expr)) {
            if (e->op == TokenType::KW_W) {  // and: short-circuit, keep value
                compile_expr(e->left.get());
                size_t j = emit_jump(OpCode::OP_JMP_IF_FALSE_PEEK, e->line);
                emit_op(OpCode::OP_POP, e->line); compile_expr(e->right.get()); patch_jump(j); return;
            }
            if (e->op == TokenType::KW_AW) {  // or
                compile_expr(e->left.get());
                size_t j = emit_jump(OpCode::OP_JMP_IF_TRUE_PEEK, e->line);
                emit_op(OpCode::OP_POP, e->line); compile_expr(e->right.get()); patch_jump(j); return;
            }
            compile_expr(e->left.get()); compile_expr(e->right.get());
            switch (e->op) {
                case TokenType::PLUS: emit_op(OpCode::OP_ADD, e->line); break;
                case TokenType::MINUS: emit_op(OpCode::OP_SUB, e->line); break;
                case TokenType::STAR: emit_op(OpCode::OP_MUL, e->line); break;
                case TokenType::SLASH: emit_op(OpCode::OP_DIV, e->line); break;
                case TokenType::PERCENT: emit_op(OpCode::OP_MOD, e->line); break;
                case TokenType::EQ: emit_op(OpCode::OP_EQ, e->line); break;
                case TokenType::NEQ: emit_op(OpCode::OP_NEQ, e->line); break;
                case TokenType::LT: emit_op(OpCode::OP_LT, e->line); break;
                case TokenType::LTE: emit_op(OpCode::OP_LTE, e->line); break;
                case TokenType::GT: emit_op(OpCode::OP_GT, e->line); break;
                case TokenType::GTE: emit_op(OpCode::OP_GTE, e->line); break;
                default: fail("3amaliya ma mde3omach f VM", e->line); break;
            }
            return;
        }
        if (auto* e = dynamic_cast<const CallExpr*>(expr)) {
            if (e->args.size() > 255 || e->kwargs.size() > 255) {
                fail("bzaf dyal arguments f nida2", e->line); return;
            }
            compile_expr(e->callee.get());
            for (const auto& a : e->args) compile_expr(a.get());
            for (const auto& kv : e->kwargs) compile_expr(kv.second.get());
            emit_op(OpCode::OP_CALL, e->line);
            emit_u8(static_cast<uint8_t>(e->args.size()), e->line);
            emit_u8(static_cast<uint8_t>(e->kwargs.size()), e->line);
            for (const auto& kv : e->kwargs) emit_u16(add_name(kv.first, e->line), e->line);
            return;
        }
        fail("3ibara ma mde3omach f VM", expr->line);
    }

    void compile_block(const std::vector<StmtPtr>& body) {
        for (const auto& st : body) {
            compile_stmt(st.get());
            if (!supported) return;
        }
    }

    void compile_stmt(const Stmt* stmt) {
        if (!supported || !stmt) return;
        if (auto* s = dynamic_cast<const ExprStmt*>(stmt)) {
            compile_expr(s->expr.get()); emit_op(OpCode::OP_POP, s->line); return;
        }
        if (auto* s = dynamic_cast<const AssignStmt*>(stmt)) {
            compile_expr(s->value.get()); emit_store_var(s->name, s->line); return;
        }
        if (auto* s = dynamic_cast<const IndexAssignStmt*>(stmt)) {
            compile_expr(s->target.get()); compile_expr(s->index.get()); compile_expr(s->value.get());
            emit_op(OpCode::OP_INDEX_SET, s->line); return;
        }
        if (auto* s = dynamic_cast<const SetAttrStmt*>(stmt)) {
            compile_expr(s->object.get()); compile_expr(s->value.get());
            emit_op(OpCode::OP_SET_ATTR, s->line);
            emit_u16(add_name(s->name, s->line), s->line); return;
        }
        if (auto* s = dynamic_cast<const ReturnStmt*>(stmt)) {
            if (s->value) compile_expr(s->value.get()); else emit_op(OpCode::OP_NONE, s->line);
            emit_op(OpCode::OP_RETURN, s->line); return;
        }
        if (dynamic_cast<const PassStmt*>(stmt)) return;
        if (auto* s = dynamic_cast<const RaiseStmt*>(stmt)) {
            compile_expr(s->message.get()); emit_op(OpCode::OP_RAISE, s->line); return;
        }
        if (auto* s = dynamic_cast<const IfStmt*>(stmt)) {
            std::vector<size_t> ends;
            for (const auto& br : s->branches) {
                compile_expr(br.condition.get());
                size_t fj = emit_jump(OpCode::OP_JMP_IF_FALSE, s->line);
                compile_block(br.body);
                ends.push_back(emit_jump(OpCode::OP_JMP, s->line));
                patch_jump(fj);
                if (!supported) return;
            }
            compile_block(s->else_body);
            for (size_t ej : ends) patch_jump(ej);
            return;
        }
        if (auto* s = dynamic_cast<const WhileStmt*>(stmt)) {  // madam
            size_t ls = chunk->code.size();
            loops.push_back(LoopContext{{}, {}, try_depth});
            compile_expr(s->condition.get());
            size_t ej = emit_jump(OpCode::OP_JMP_IF_FALSE, s->line);
            compile_block(s->body);
            patch_jump_to(emit_jump(OpCode::OP_JMP, s->line), ls);
            patch_jump(ej);
            for (size_t bj : loops.back().break_jumps) patch_jump(bj);
            for (size_t cj : loops.back().continue_jumps) patch_jump_to(cj, ls);
            loops.pop_back();
            return;
        }
        if (auto* s = dynamic_cast<const ForStmt*>(stmt)) {  // kol ... f ...
            compile_for(s);
            return;
        }
        if (auto* s = dynamic_cast<const BreakStmt*>(stmt)) {  // hbas
            if (loops.empty()) { emit_raise_const("hbas kharij halaqa", s->line); return; }
            emit_pop_tries(loops.back().try_depth_at_loop, s->line);
            loops.back().break_jumps.push_back(emit_jump(OpCode::OP_JMP, s->line));
            return;
        }
        if (auto* s = dynamic_cast<const ContinueStmt*>(stmt)) {  // kml
            if (loops.empty()) { emit_raise_const("kml kharij halaqa", s->line); return; }
            emit_pop_tries(loops.back().try_depth_at_loop, s->line);
            loops.back().continue_jumps.push_back(emit_jump(OpCode::OP_JMP, s->line));
            return;
        }
        if (auto* s = dynamic_cast<const TryStmt*>(stmt)) {  // jareb / khata
            emit_op(OpCode::OP_SETUP_TRY, s->line);
            if (!s->err_var.empty()) register_module_var(s->err_var, s->line);
            emit_u16(s->err_var.empty() ? kNoName : get_or_add_local(s->err_var, s->line), s->line);
            emit_u16(kNoName, s->line);  // globals synced via module_vars
            size_t handler_pos = chunk->code.size();
            emit_i32(0, s->line);  // i32 last: patch_jump measures from its end
            try_depth++;
            compile_block(s->try_body);
            try_depth--;
            emit_op(OpCode::OP_POP_TRY, s->line);
            size_t end_jump = emit_jump(OpCode::OP_JMP, s->line);
            patch_jump(handler_pos);
            compile_block(s->catch_body);
            patch_jump(end_jump);
            return;
        }
        if (auto* s = dynamic_cast<const FuncDefStmt*>(stmt)) {  // dir
            if (!module_level) {
                // Nested functions capture enclosing locals in the
                // interpreter; the VM has no upvalues, so tree-walk them.
                fail("wadifa dakhil wadifa (nested function)", s->line);
                return;
            }
            if (chunk->functions.size() >= kNoName) { fail("bzaf dyal wada2if", s->line); return; }
            BytecodeChunk::NestedFunc nf;
            nf.decl = s;
            nf.chunk = compile_func_to_bytecode(s);  // may be null: tree-walk
            uint16_t idx = static_cast<uint16_t>(chunk->functions.size());
            chunk->functions.push_back(std::move(nf));
            emit_op(OpCode::OP_MAKE_FUNCTION, s->line);
            emit_u16(idx, s->line);
            emit_store_var(s->name, s->line);
            return;
        }
        if (auto* s = dynamic_cast<const ClassDefStmt*>(stmt)) {  // klas
            if (!module_level) { fail("klas dakhil wadifa", s->line); return; }
            if (chunk->classes.size() >= kNoName) { fail("bzaf dyal klasat", s->line); return; }
            BytecodeChunk::NestedClass nc;
            nc.decl = s;
            for (const auto& m : s->methods) {
                BytecodeChunk::NestedFunc nf;
                nf.decl = m.get();
                nf.chunk = compile_func_to_bytecode(m.get());
                nc.methods.push_back(std::move(nf));
            }
            uint16_t idx = static_cast<uint16_t>(chunk->classes.size());
            chunk->classes.push_back(std::move(nc));
            emit_op(OpCode::OP_MAKE_CLASS, s->line);
            emit_u16(idx, s->line);
            emit_store_var(s->name, s->line);
            return;
        }
        if (auto* s = dynamic_cast<const ImportStmt*>(stmt)) {  // jib
            if (!module_level) {
                // Function-local import binds into the activation env in
                // the interpreter; tree-walk those functions instead.
                fail("jib dakhil wadifa", s->line);
                return;
            }
            if (s->items.size() >= kNoName) { fail("bzaf dyal 3anasir f jib", s->line); return; }
            // Known bound names get module-var slots so later reads see
            // the imported values; plain `jib mod` fields are bound into
            // globals at runtime and read via OP_LOAD_GLOBAL.
            register_module_var(s->module_name, s->line);
            if (!s->alias.empty()) register_module_var(s->alias, s->line);
            for (const auto& item : s->items) register_module_var(item, s->line);
            emit_op(OpCode::OP_IMPORT, s->line);
            emit_u16(add_name(s->module_name, s->line), s->line);
            emit_u16(s->alias.empty() ? kNoName : add_name(s->alias, s->line), s->line);
            emit_u16(static_cast<uint16_t>(s->items.size()), s->line);
            for (const auto& item : s->items) emit_u16(add_name(item, s->line), s->line);
            return;
        }
        fail("ta3lima ma mde3omach f VM", stmt->line);
    }

    void emit_raise_const(const std::string& msg, int line) {
        emit_op(OpCode::OP_CONST, line);
        emit_u16(add_const(Value(msg), line), line);
        emit_op(OpCode::OP_RAISE, line);
    }
    void emit_pop_tries(int target_depth, int line) {
        for (int i = try_depth; i > target_depth; --i) emit_op(OpCode::OP_POP_TRY, line);
    }

    void compile_for(const ForStmt* s) {
        uint16_t var_slot = get_or_add_local(s->var_name, s->line);
        register_module_var(s->var_name, s->line);
        uint16_t var_name = kNoName;  // globals synced via module_vars
        auto* call = dynamic_cast<const CallExpr*>(s->iterable.get());
        auto* cv = call ? dynamic_cast<const VariableExpr*>(call->callee.get()) : nullptr;
        if (cv && cv->name == "hata" && call->kwargs.empty() &&
            call->args.size() >= 1 && call->args.size() <= 3) {
            // kol i f hata(...) -- same fast path as the interpreter.
            if (call->args.size() == 1) {
                emit_op(OpCode::OP_CONST, s->line);
                emit_u16(add_const(Value(0.0), s->line), s->line);
                compile_expr(call->args[0].get());
                emit_op(OpCode::OP_CONST, s->line);
                emit_u16(add_const(Value(1.0), s->line), s->line);
            } else {
                compile_expr(call->args[0].get());
                compile_expr(call->args[1].get());
                if (call->args.size() == 3) compile_expr(call->args[2].get());
                else {
                    emit_op(OpCode::OP_CONST, s->line);
                    emit_u16(add_const(Value(1.0), s->line), s->line);
                }
            }
            if (!supported) return;
            uint16_t cur = alloc_temp_local(s->line);
            uint16_t limit = alloc_temp_local(s->line);
            uint16_t step = alloc_temp_local(s->line);
            emit_op(OpCode::OP_FOR_RANGE_INIT, s->line);
            emit_u16(var_slot, s->line); emit_u16(cur, s->line);
            emit_u16(limit, s->line); emit_u16(step, s->line);
            emit_u16(var_name, s->line);
            size_t exit_pos = chunk->code.size(); emit_i32(0, s->line);
            size_t body_start = chunk->code.size();
            loops.push_back(LoopContext{{}, {}, try_depth});
            compile_block(s->body);
            size_t step_pos = chunk->code.size();
            for (size_t cj : loops.back().continue_jumps) patch_jump_to(cj, step_pos);
            emit_op(OpCode::OP_FOR_RANGE_STEP, s->line);
            emit_u16(var_slot, s->line); emit_u16(cur, s->line);
            emit_u16(limit, s->line); emit_u16(step, s->line);
            emit_u16(var_name, s->line);
            size_t loop_pos = chunk->code.size(); emit_i32(0, s->line);
            patch_jump_to(loop_pos, body_start);
            patch_jump(exit_pos);
            for (size_t bj : loops.back().break_jumps) patch_jump(bj);
            loops.pop_back();
            return;
        }
        // Generic iterable: lista / nas / daftar (snapshot at loop start).
        compile_expr(s->iterable.get());
        if (!supported) return;
        uint16_t iter_temp = alloc_temp_local(s->line);
        uint16_t idx_temp = alloc_temp_local(s->line);
        emit_op(OpCode::OP_FOR_ITER_INIT, s->line);
        emit_u16(iter_temp, s->line); emit_u16(idx_temp, s->line);
        size_t head = chunk->code.size();
        emit_op(OpCode::OP_FOR_ITER_NEXT, s->line);
        emit_u16(var_slot, s->line); emit_u16(iter_temp, s->line);
        emit_u16(idx_temp, s->line); emit_u16(var_name, s->line);
        size_t exit_pos = chunk->code.size(); emit_i32(0, s->line);
        loops.push_back(LoopContext{{}, {}, try_depth});
        compile_block(s->body);
        for (size_t cj : loops.back().continue_jumps) patch_jump_to(cj, head);
        patch_jump_to(emit_jump(OpCode::OP_JMP, s->line), head);
        patch_jump(exit_pos);
        for (size_t bj : loops.back().break_jumps) patch_jump(bj);
        loops.pop_back();
    }
};

double expect_number(const Value& v, int line, const char* msg) {
    if (!v.is_number()) throw RuntimeError(msg, line);
    return std::get<double>(v.data);
}

// Operand stack with inline storage: avoids a heap allocation per call
// in the common case (recursion-heavy code). resize() only shrinks.
struct ValueStack {
    std::array<Value, 24> small;
    std::vector<Value> big;
    size_t n = 0;
    bool spilled = false;
    void push_back(Value v) {
        if (!spilled && n < small.size()) { small[n++] = std::move(v); return; }
        if (!spilled) {
            spilled = true;
            big.assign(small.begin(), small.begin() + static_cast<long>(n));
        }
        big.push_back(std::move(v));
        n = big.size();
    }
    template <typename... Args> void emplace_back(Args&&... args) {
        push_back(Value(std::forward<Args>(args)...));
    }
    Value& back() { return spilled ? big.back() : small[n - 1]; }
    void pop_back() {
        if (spilled) { big.pop_back(); n = big.size(); }
        else n--;
    }
    size_t size() const { return n; }
    bool empty() const { return n == 0; }
    Value& operator[](size_t i) { return spilled ? big[i] : small[i]; }
    void resize(size_t m) {
        if (spilled) big.resize(m);
        n = m;
    }
};

Value run_vm_impl(Interpreter& interp, const BytecodeChunk& chunk,
                  const Value* args, size_t argc,
                  const std::shared_ptr<Environment>& closure);

}  // namespace

std::shared_ptr<BytecodeChunk> compile_func_to_bytecode(const FuncDefStmt* fn) {
    if (!fn) return nullptr;
    // *args/**kwargs are bound by the interpreter into the function env;
    // the VM has no slots for them, so tree-walk those functions.
    // (Default values are fine: call_value binds them before the VM runs.)
    if (!fn->vararg.empty() || !fn->kwarg.empty()) return nullptr;
    BytecodeCompiler comp(fn->name);
    for (const auto& p : fn->params) comp.get_or_add_local(p, fn->line);
    comp.compile_block(fn->body);
    if (!comp.supported) return nullptr;
    comp.emit_op(OpCode::OP_NONE, fn->line);
    comp.emit_op(OpCode::OP_RETURN, fn->line);
    return comp.chunk;
}

std::shared_ptr<BytecodeChunk> compile_program_to_bytecode(
    const std::vector<StmtPtr>& stmts, std::string* error, int* error_line) {
    BytecodeCompiler comp("<program>", /*module=*/true);
    comp.compile_block(stmts);
    if (!comp.supported) {
        if (error) *error = comp.unsupported_reason;
        if (error_line) *error_line = comp.unsupported_line;
        return nullptr;
    }
    comp.emit_op(OpCode::OP_NONE, 0);
    comp.emit_op(OpCode::OP_RETURN, 0);
    return comp.chunk;
}

namespace {
// Mirrors Interpreter::kMaxRecursionDepth (500 function activations),
// +1 for the module chunk itself. Guards the direct-call fast path,
// which bypasses Interpreter::call_value's own depth check.
thread_local int vm_depth = 0;
struct DepthGuard {
    DepthGuard(int line) {
        if (++vm_depth > 501) {
            --vm_depth;
            throw RuntimeError("Tjawzti l-had l-aqsa dyal t-tikrar (Recursion limit)", line);
        }
    }
    ~DepthGuard() { --vm_depth; }
};

Value run_vm_impl(Interpreter& interp, const BytecodeChunk& chunk,
                  const Value* args, size_t argc,
                  const std::shared_ptr<Environment>& closure) {
    DepthGuard depth_guard(0);
    std::array<Value, 16> locals_small;
    std::vector<Value> locals_big;
    Value* locals = locals_small.data();
    if (chunk.num_locals > locals_small.size()) {
        locals_big.resize(chunk.num_locals);
        locals = locals_big.data();
    }
    std::array<char, 16> local_set_small{};
    std::vector<char> local_set_big;
    char* local_set = local_set_small.data();
    if (chunk.num_locals > local_set_small.size()) {
        local_set_big.assign(chunk.num_locals, 0);
        local_set = local_set_big.data();
    }
    for (size_t i = 0; i < argc && i < chunk.num_locals; ++i) {
        locals[i] = args[i];
        local_set[i] = 1;
    }
    ValueStack stack;
    const uint8_t* code = chunk.code.data();
    const size_t code_len = chunk.code.size();
    size_t ip = 0;

    struct Handler {
        size_t handler_ip;
        size_t stack_depth;
        uint16_t err_slot;
        uint16_t err_name;
    };
    std::vector<Handler> handlers;

    auto r16 = [&]() -> uint16_t {
        uint16_t v = static_cast<uint16_t>(code[ip] | (code[ip + 1] << 8));
        ip += 2;
        return v;
    };
    auto r32 = [&]() -> int32_t {
        uint32_t u = static_cast<uint32_t>(code[ip]) |
                     (static_cast<uint32_t>(code[ip + 1]) << 8) |
                     (static_cast<uint32_t>(code[ip + 2]) << 16) |
                     (static_cast<uint32_t>(code[ip + 3]) << 24);
        ip += 4;
        return static_cast<int32_t>(u);
    };
    auto jump_to = [&](int32_t off, int line) {
        int64_t target = static_cast<int64_t>(ip) + off;
        if (target < 0 || target > static_cast<int64_t>(code_len))
            throw RuntimeError("VM: qafza kharij l-code (bug)", line);
        ip = static_cast<size_t>(target);
    };
    auto pop = [&](int line) -> Value {
        if (stack.empty()) throw RuntimeError("VM: stack khawi (bug)", line);
        Value v = std::move(stack.back());
        stack.pop_back();
        return v;
    };
    auto sync_global = [&](uint16_t name_idx, const Value& v) {
        if (name_idx != kNoName && closure) closure->set(chunk.names[name_idx], v);
    };
    // Publish top-level variables to globals before anything that can
    // observe them (calls, class creation, leaving the module).
    auto sync_module_vars = [&]() {
        if (!closure) return;
        for (const auto& mv : chunk.module_vars)
            if (local_set[mv.first]) closure->set(mv.second, locals[mv.first]);
    };

    while (true) {
        try {
            while (ip < code_len) {
                int line = chunk.lines[ip];
                OpCode op = static_cast<OpCode>(code[ip++]);
                switch (op) {
                    case OpCode::OP_CONST: stack.push_back(chunk.constants[r16()]); break;
                    case OpCode::OP_NONE: stack.emplace_back(); break;
                    case OpCode::OP_TRUE: stack.emplace_back(true); break;
                    case OpCode::OP_FALSE: stack.emplace_back(false); break;
                    case OpCode::OP_POP: (void)pop(line); break;
                    case OpCode::OP_DUP:
                        if (stack.empty()) throw RuntimeError("VM: stack khawi (bug)", line);
                        stack.push_back(stack.back());
                        break;
                    case OpCode::OP_LOAD_LOCAL: {
                        uint16_t slot = r16();
                        uint16_t name = r16();
                        if (local_set[slot]) stack.push_back(locals[slot]);
                        else if (closure) stack.push_back(closure->get(chunk.names[name], line));
                        else throw RuntimeError("Motaghayir '" + chunk.names[name] + "' ma m3rrafch", line);
                        break;
                    }
                    case OpCode::OP_STORE_LOCAL: {
                        uint16_t slot = r16();
                        locals[slot] = pop(line);
                        local_set[slot] = 1;
                        break;
                    }
                    case OpCode::OP_LOAD_GLOBAL: {
                        uint16_t name = r16();
                        if (!closure) throw RuntimeError("Motaghayir '" + chunk.names[name] + "' ma m3rrafch", line);
                        stack.push_back(closure->get(chunk.names[name], line));
                        break;
                    }
                    case OpCode::OP_STORE_GLOBAL: {
                        uint16_t name = r16();
                        Value v = pop(line);
                        if (closure) closure->set(chunk.names[name], v);
                        break;
                    }
                    case OpCode::OP_MAKE_FUNCTION: {
                        const auto& nf = chunk.functions[r16()];
                        auto fn = std::make_shared<LailangFunc>(
                            LailangFunc{nf.decl, closure, nullptr, nf.chunk});
                        stack.emplace_back(fn);
                        break;
                    }
                    case OpCode::OP_MAKE_CLASS: {
                        sync_module_vars();  // parent class may be a module var
                        const auto& nc = chunk.classes[r16()];
                        auto klass = std::make_shared<LailangClass>();
                        klass->name = nc.decl->name;
                        if (!nc.decl->parent_name.empty()) {
                            if (!closure) throw RuntimeError("L-ab '" + nc.decl->parent_name + "' ma m3rrafch", line);
                            Value pval = closure->get(nc.decl->parent_name, line);
                            if (!std::holds_alternative<std::shared_ptr<LailangClass>>(pval.data))
                                throw RuntimeError("L-ab '" + nc.decl->parent_name + "' machi klas", line);
                            klass->superclass = std::get<std::shared_ptr<LailangClass>>(pval.data);
                        }
                        for (const auto& m : nc.methods) {
                            klass->methods[m.decl->name] = std::make_shared<LailangFunc>(
                                LailangFunc{m.decl, closure, nullptr, m.chunk});
                        }
                        stack.emplace_back(klass);
                        break;
                    }
                    case OpCode::OP_RAISE: {
                        Value msg = pop(line);
                        throw RuntimeError(msg.to_string(), line);
                    }
                    case OpCode::OP_IMPORT: {
                        uint16_t mod_idx = r16();
                        uint16_t alias_idx = r16();
                        uint16_t item_count = r16();
                        std::vector<std::string> items;
                        items.reserve(item_count);
                        for (uint16_t i = 0; i < item_count; ++i)
                            items.push_back(chunk.names[r16()]);
                        if (!closure)
                            throw RuntimeError("VM: jib bla bi2a (bug)", line);
                        sync_module_vars();
                        auto bindings = interp.import_bindings(
                            chunk.names[mod_idx],
                            alias_idx == kNoName ? std::string() : chunk.names[alias_idx],
                            items, line, closure);
                        // Mirror bindings into module-var slots so compiled
                        // reads (OP_LOAD_LOCAL) see imported values, and a
                        // plain import overwriting an earlier local wins.
                        for (const auto& [name, val] : bindings)
                            for (const auto& mv : chunk.module_vars)
                                if (mv.second == name) {
                                    locals[mv.first] = val;
                                    local_set[mv.first] = 1;
                                }
                        break;
                    }
                    case OpCode::OP_SETUP_TRY: {
                        uint16_t err_slot = r16();
                        uint16_t err_name = r16();
                        int32_t off = r32();
                        int64_t target = static_cast<int64_t>(ip) + off;
                        if (target < 0 || target > static_cast<int64_t>(code_len))
                            throw RuntimeError("VM: qafza kharij l-code (bug)", line);
                        handlers.push_back(Handler{static_cast<size_t>(target),
                                                   stack.size(), err_slot, err_name});
                        break;
                    }
                    case OpCode::OP_POP_TRY:
                        if (!handlers.empty()) handlers.pop_back();
                        break;
                    case OpCode::OP_BUILD_LIST: {
                        uint16_t cnt = r16();
                        if (stack.size() < cnt) throw RuntimeError("VM: stack khawi (bug)", line);
                        auto list = std::make_shared<std::vector<Value>>();
                        size_t st = stack.size() - cnt;
                        list->reserve(cnt);
                        for (size_t i = st; i < stack.size(); ++i) list->push_back(std::move(stack[i]));
                        stack.resize(st);
                        stack.emplace_back(list);
                        break;
                    }
                    case OpCode::OP_BUILD_DICT: {
                        uint16_t cnt = r16();
                        if (stack.size() < static_cast<size_t>(cnt) * 2)
                            throw RuntimeError("VM: stack khawi (bug)", line);
                        auto dict = std::make_shared<std::unordered_map<std::string, Value>>();
                        size_t st = stack.size() - static_cast<size_t>(cnt) * 2;
                        for (size_t i = st; i < stack.size(); i += 2) {
                            if (!stack[i].is_string())
                                throw RuntimeError("Key f daftar khaso ykon nas", line);
                            (*dict)[std::get<std::string>(stack[i].data)] = std::move(stack[i + 1]);
                        }
                        stack.resize(st);
                        stack.emplace_back(dict);
                        break;
                    }
                    case OpCode::OP_INDEX_GET: {
                        Value idx = pop(line);
                        Value t = pop(line);
                        if (t.is_list()) {
                            if (!idx.is_number()) throw RuntimeError("Index khaso ykon raqm", line);
                            const auto& vec = *std::get<ListPtr>(t.data);
                            long long i = static_cast<long long>(std::get<double>(idx.data));
                            if (i < 0) i += static_cast<long long>(vec.size());
                            if (i < 0 || static_cast<size_t>(i) >= vec.size())
                                throw RuntimeError("Index kharij l-hodod", line);
                            stack.push_back(vec[static_cast<size_t>(i)]);
                        } else if (t.is_dict()) {
                            if (!idx.is_string()) throw RuntimeError("Key f daftar khaso ykon nas", line);
                            const auto& mp = *std::get<DictPtr>(t.data);
                            const auto& key = std::get<std::string>(idx.data);
                            auto it = mp.find(key);
                            if (it == mp.end())
                                throw RuntimeError("Key '" + key + "' ma kaynch f daftar", line);
                            stack.push_back(it->second);
                        } else if (t.is_string()) {
                            if (!idx.is_number()) throw RuntimeError("Index khaso ykon raqm", line);
                            const auto& s = std::get<std::string>(t.data);
                            long long i = static_cast<long long>(std::get<double>(idx.data));
                            if (i < 0) i += static_cast<long long>(s.size());
                            if (i < 0 || static_cast<size_t>(i) >= s.size())
                                throw RuntimeError("Index kharij l-hodod", line);
                            stack.emplace_back(std::string(1, s[static_cast<size_t>(i)]));
                        } else {
                            throw RuntimeError("Ma ymknch t-indexi had l-naw", line);
                        }
                        break;
                    }
                    case OpCode::OP_INDEX_SET: {
                        Value v = pop(line);
                        Value idx = pop(line);
                        Value t = pop(line);
                        if (t.is_list()) {
                            if (!idx.is_number()) throw RuntimeError("Index dyal lista khaso ykon raqm", line);
                            auto& vec = *std::get<ListPtr>(t.data);
                            long long i = static_cast<long long>(std::get<double>(idx.data));
                            if (i < 0) i += static_cast<long long>(vec.size());
                            if (i < 0 || static_cast<size_t>(i) >= vec.size())
                                throw RuntimeError("Index kharij l-hodod", line);
                            vec[static_cast<size_t>(i)] = std::move(v);
                        } else if (t.is_dict()) {
                            if (!idx.is_string()) throw RuntimeError("Key dyal daftar khaso ykon nas", line);
                            (*std::get<DictPtr>(t.data))[std::get<std::string>(idx.data)] = std::move(v);
                        } else {
                            throw RuntimeError("Index assignment khaso lista aw daftar", line);
                        }
                        break;
                    }
                    case OpCode::OP_GET_ATTR: {
                        const std::string& an = chunk.names[r16()];
                        Value obj = pop(line);
                        if (!obj.is_instance())
                            throw RuntimeError("Ghir kainat dyal klas li 3andhom khasa2is", line);
                        auto inst = std::get<std::shared_ptr<LailangInstance>>(obj.data);
                        auto fit = inst->fields.find(an);
                        if (fit != inst->fields.end()) {
                            stack.push_back(fit->second);
                        } else {
                            std::shared_ptr<LailangFunc> mfn;
                            for (auto c = inst->klass; c; c = c->superclass) {
                                auto mit = c->methods.find(an);
                                if (mit != c->methods.end()) { mfn = mit->second; break; }
                            }
                            if (!mfn)
                                throw RuntimeError("Khasia '" + an + "' ma kaynach f '" +
                                                       inst->klass->name + "'", line);
                            auto b = std::make_shared<LailangFunc>(*mfn);
                            b->bound_self = std::make_shared<Value>(obj);
                            stack.emplace_back(b);
                        }
                        break;
                    }
                    case OpCode::OP_SET_ATTR: {
                        const std::string& an = chunk.names[r16()];
                        Value v = pop(line);
                        Value obj = pop(line);
                        if (!obj.is_instance())
                            throw RuntimeError("Ghir kainat dyal klas li 3andhom khasa2is", line);
                        std::get<std::shared_ptr<LailangInstance>>(obj.data)->fields[an] = std::move(v);
                        break;
                    }
                    case OpCode::OP_ADD: {
                        Value r = pop(line);
                        Value& l = stack.back();
                        if (l.is_number() && r.is_number())
                            l = Value(std::get<double>(l.data) + std::get<double>(r.data));
                        else if (l.is_string() && r.is_string())
                            l = Value(std::get<std::string>(l.data) + std::get<std::string>(r.data));
                        else
                            throw RuntimeError("'+' khaso jooj arqam aw jooj nosos", line);
                        break;
                    }
                    case OpCode::OP_SUB: {
                        Value r = pop(line);
                        double rv = expect_number(r, line, "'-' khaso arqam");
                        double lv = expect_number(stack.back(), line, "'-' khaso arqam");
                        stack.back() = Value(lv - rv);
                        break;
                    }
                    case OpCode::OP_MUL: {
                        Value r = pop(line);
                        double rv = expect_number(r, line, "'*' khaso arqam");
                        double lv = expect_number(stack.back(), line, "'*' khaso arqam");
                        stack.back() = Value(lv * rv);
                        break;
                    }
                    case OpCode::OP_DIV: {
                        Value r = pop(line);
                        double rv = expect_number(r, line, "'/' khaso arqam");
                        double lv = expect_number(stack.back(), line, "'/' khaso arqam");
                        if (rv == 0.0) throw RuntimeError("Ma ymknch tqsem 3la 0", line);
                        stack.back() = Value(lv / rv);
                        break;
                    }
                    case OpCode::OP_MOD: {
                        Value r = pop(line);
                        double rv = expect_number(r, line, "'%' khaso arqam");
                        double lv = expect_number(stack.back(), line, "'%' khaso arqam");
                        long long ri = static_cast<long long>(rv);
                        if (ri == 0) throw RuntimeError("Ma ymknch tqsem 3la 0", line);
                        long long li = static_cast<long long>(lv);
                        // LLONG_MIN % -1 would overflow (UB); result is 0.
                        stack.back() = Value(ri == -1 ? 0.0
                                                      : static_cast<double>(li % ri));
                        break;
                    }
                    case OpCode::OP_NEG: {
                        double v = expect_number(stack.back(), line, "'-' khaso raqm");
                        stack.back() = Value(-v);
                        break;
                    }
                    case OpCode::OP_NOT:
                        stack.back() = Value(!stack.back().is_truthy());
                        break;
                    case OpCode::OP_EQ: {
                        Value r = pop(line);
                        stack.back() = Value(deep_equal(stack.back(), r));
                        break;
                    }
                    case OpCode::OP_NEQ: {
                        Value r = pop(line);
                        stack.back() = Value(!deep_equal(stack.back(), r));
                        break;
                    }
                    case OpCode::OP_LT: case OpCode::OP_LTE:
                    case OpCode::OP_GT: case OpCode::OP_GTE: {
                        const char* sym = op == OpCode::OP_LT ? "'<' khaso arqam"
                                        : op == OpCode::OP_LTE ? "'<=' khaso arqam"
                                        : op == OpCode::OP_GT ? "'>' khaso arqam"
                                                              : "'>=' khaso arqam";
                        Value r = pop(line);
                        double rv = expect_number(r, line, sym);
                        double lv = expect_number(stack.back(), line, sym);
                        bool res = op == OpCode::OP_LT ? lv < rv
                                 : op == OpCode::OP_LTE ? lv <= rv
                                 : op == OpCode::OP_GT ? lv > rv : lv >= rv;
                        stack.back() = Value(res);
                        break;
                    }
                    case OpCode::OP_JMP: jump_to(r32(), line); break;
                    case OpCode::OP_JMP_IF_FALSE: {
                        int32_t off = r32();
                        bool c = pop(line).is_truthy();
                        if (!c) jump_to(off, line);
                        break;
                    }
                    case OpCode::OP_JMP_IF_TRUE_PEEK: {
                        int32_t off = r32();
                        if (stack.back().is_truthy()) jump_to(off, line);
                        break;
                    }
                    case OpCode::OP_JMP_IF_FALSE_PEEK: {
                        int32_t off = r32();
                        if (!stack.back().is_truthy()) jump_to(off, line);
                        break;
                    }
                    case OpCode::OP_FOR_HATA_INIT:
                    case OpCode::OP_FOR_HATA_STEP:
                        throw RuntimeError("VM: opcode qadim (bug)", line);
                    case OpCode::OP_FOR_RANGE_INIT: {
                        uint16_t var = r16(), cur = r16(), limit = r16(), step = r16(), name = r16();
                        int32_t exit_off = r32();
                        double step_v = expect_number(pop(line), line, "hata() arguments khashom ykono arqam");
                        double stop_v = expect_number(pop(line), line, "hata() arguments khashom ykono arqam");
                        double start_v = expect_number(pop(line), line, "hata() arguments khashom ykono arqam");
                        if (step_v == 0) throw RuntimeError("hata() step ma ymknch ykon 0", line);
                        locals[cur] = Value(start_v); local_set[cur] = 1;
                        locals[limit] = Value(stop_v); local_set[limit] = 1;
                        locals[step] = Value(step_v); local_set[step] = 1;
                        locals[var] = Value(start_v); local_set[var] = 1;
                        sync_global(name, locals[var]);
                        bool go = step_v > 0 ? start_v < stop_v : start_v > stop_v;
                        if (!go) jump_to(exit_off, line);
                        break;
                    }
                    case OpCode::OP_FOR_RANGE_STEP: {
                        uint16_t var = r16(), cur = r16(), limit = r16(), step = r16(), name = r16();
                        int32_t loop_off = r32();
                        double step_v = std::get<double>(locals[step].data);
                        double next = std::get<double>(locals[cur].data) + step_v;
                        locals[cur] = Value(next);
                        bool go = step_v > 0 ? next < std::get<double>(locals[limit].data)
                                             : next > std::get<double>(locals[limit].data);
                        if (go) {
                            locals[var] = Value(next);
                            local_set[var] = 1;
                            sync_global(name, locals[var]);
                            jump_to(loop_off, line);
                        }
                        break;
                    }
                    case OpCode::OP_FOR_ITER_INIT: {
                        uint16_t iter_temp = r16(), idx_temp = r16();
                        Value iter = pop(line);
                        auto items = std::make_shared<std::vector<Value>>();
                        if (iter.is_list()) {
                            *items = *std::get<ListPtr>(iter.data);  // snapshot
                        } else if (iter.is_string()) {
                            for (char c : std::get<std::string>(iter.data))
                                items->emplace_back(std::string(1, c));
                        } else if (iter.is_dict()) {
                            for (const auto& kv : *std::get<DictPtr>(iter.data))
                                items->emplace_back(kv.first);
                        } else {
                            throw RuntimeError("Ma ymknch ndoro b 'kol' 3la had l-naw", line);
                        }
                        locals[iter_temp] = Value(items); local_set[iter_temp] = 1;
                        locals[idx_temp] = Value(0.0); local_set[idx_temp] = 1;
                        break;
                    }
                    case OpCode::OP_FOR_ITER_NEXT: {
                        uint16_t var = r16(), iter_temp = r16(), idx_temp = r16(), name = r16();
                        int32_t exit_off = r32();
                        const auto& items = *std::get<ListPtr>(locals[iter_temp].data);
                        size_t idx = static_cast<size_t>(std::get<double>(locals[idx_temp].data));
                        if (idx >= items.size()) {
                            jump_to(exit_off, line);
                        } else {
                            locals[var] = items[idx];
                            local_set[var] = 1;
                            locals[idx_temp] = Value(static_cast<double>(idx + 1));
                            sync_global(name, locals[var]);
                        }
                        break;
                    }
                    case OpCode::OP_CALL: {
                        uint8_t argc = code[ip++];
                        uint8_t kwargc = code[ip++];
                        std::vector<std::string> kw_names;
                        kw_names.reserve(kwargc);
                        for (uint8_t i = 0; i < kwargc; ++i) kw_names.push_back(chunk.names[r16()]);
                        size_t total = static_cast<size_t>(argc) + kwargc;
                        if (stack.size() < total + 1)
                            throw RuntimeError("VM: stack khawi (bug)", line);
                        size_t b = stack.size() - total;
                        sync_module_vars();
                        // Fast path: exact-arity call to a bytecode function
                        // with no kwargs/*args/**kwargs. Binding is then
                        // trivial, so run it directly instead of paying
                        // Interpreter::call_value's allocation-heavy binding.
                        // Anything else falls through to call_value, which
                        // owns defaults/kwargs/native/class semantics.
                        if (kwargc == 0 &&
                            std::holds_alternative<std::shared_ptr<LailangFunc>>(stack[b - 1].data)) {
                            const LailangFunc* lf =
                                std::get<std::shared_ptr<LailangFunc>>(stack[b - 1].data).get();
                            size_t want = lf->decl ? lf->decl->params.size() : 0;
                            size_t have = static_cast<size_t>(argc) + (lf->bound_self ? 1 : 0);
                            if (lf->bytecode && lf->decl && lf->decl->vararg.empty() &&
                                lf->decl->kwarg.empty() && have == want) {
                                std::array<Value, 16> fargs_small;
                                std::vector<Value> fargs_big;
                                Value* fargs = fargs_small.data();
                                if (want > fargs_small.size()) {
                                    fargs_big.resize(want);
                                    fargs = fargs_big.data();
                                }
                                size_t fi = 0;
                                if (lf->bound_self) fargs[fi++] = *lf->bound_self;
                                for (uint8_t i = 0; i < argc; ++i)
                                    fargs[fi++] = std::move(stack[b + i]);
                                const BytecodeChunk* chunk_ptr = lf->bytecode.get();
                                auto closure_ptr = lf->closure;
                                Value callee_keep = stack[b - 1];  // keep lf alive
                                stack.resize(b - 1);
                                stack.push_back(run_vm_impl(interp, *chunk_ptr, fargs,
                                                            want, closure_ptr));
                                break;
                            }
                        }
                        std::vector<Value> cargs(argc);
                        std::vector<std::pair<std::string, Value>> kwargs;
                        kwargs.reserve(kwargc);
                        for (uint8_t i = 0; i < argc; ++i) cargs[i] = std::move(stack[b + i]);
                        for (uint8_t i = 0; i < kwargc; ++i)
                            kwargs.emplace_back(kw_names[i], std::move(stack[b + argc + i]));
                        stack.resize(b);
                        Value callee = pop(line);
                        stack.push_back(interp.call_value(callee, cargs, line, kwargs));
                        break;
                    }
                    case OpCode::OP_RETURN:
                        sync_module_vars();
                        return stack.empty() ? Value() : std::move(stack.back());
                }
            }
            return Value();
        } catch (const RuntimeError& e) {
            if (handlers.empty()) throw;
            Handler h = handlers.back();
            handlers.pop_back();
            if (stack.size() > h.stack_depth) stack.resize(h.stack_depth);
            if (h.err_slot != kNoName) {
                locals[h.err_slot] = Value(std::string(e.what()));
                local_set[h.err_slot] = 1;
            }
            if (h.err_name != kNoName && closure)
                closure->set(chunk.names[h.err_name], Value(std::string(e.what())));
            ip = h.handler_ip;
        }
    }
}
}  // namespace

Value run_bytecode_vm(Interpreter& interp, const BytecodeChunk& chunk,
                      const std::vector<Value>& args,
                      const std::shared_ptr<Environment>& closure, int) {
    return run_vm_impl(interp, chunk, args.data(), args.size(), closure);
}
}  // namespace lailang
