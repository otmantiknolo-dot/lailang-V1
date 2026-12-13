#include "vm.hpp"
#include "interpreter.hpp"
#include <cmath>
#include <unordered_map>

namespace lailang {
namespace {
class BytecodeCompiler {
public:
    std::shared_ptr<BytecodeChunk> chunk;
    std::unordered_map<std::string, uint16_t> locals_map, names_map;
    bool supported = true;
    struct LoopContext { size_t continue_target = 0; std::vector<size_t> break_jumps, continue_jumps; };
    std::vector<LoopContext> loops;

    explicit BytecodeCompiler(const std::string& name) {
        chunk = std::make_shared<BytecodeChunk>();
        chunk->func_name = name;
    }
    uint16_t get_or_add_local(const std::string& name) {
        auto it = locals_map.find(name);
        if (it != locals_map.end()) return it->second;
        uint16_t slot = chunk->num_locals++;
        locals_map[name] = slot;
        return slot;
    }
    uint16_t alloc_temp_local() { return chunk->num_locals++; }
    uint16_t add_const(const Value& v) { chunk->constants.push_back(v); return static_cast<uint16_t>(chunk->constants.size() - 1); }
    uint16_t add_name(const std::string& s) {
        auto it = names_map.find(s);
        if (it != names_map.end()) return it->second;
        uint16_t idx = static_cast<uint16_t>(chunk->names.size());
        chunk->names.push_back(s);
        names_map[s] = idx;
        return idx;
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
        chunk->code[pos] = u & 0xFF; chunk->code[pos+1] = (u>>8)&0xFF;
        chunk->code[pos+2] = (u>>16)&0xFF; chunk->code[pos+3] = (u>>24)&0xFF;
    }
    void patch_jump(size_t pos) { patch_jump_to(pos, chunk->code.size()); }

    void compile_expr(const Expr* expr) {
        if (!supported || !expr) return;
        if (auto* e = dynamic_cast<const LiteralExpr*>(expr)) {
            if (e->kind == LiteralExpr::Kind::NUMBER) { emit_op(OpCode::OP_CONST, e->line); emit_u16(add_const(Value(e->num_val)), e->line); }
            else if (e->kind == LiteralExpr::Kind::STRING) { emit_op(OpCode::OP_CONST, e->line); emit_u16(add_const(Value(e->str_val)), e->line); }
            else if (e->kind == LiteralExpr::Kind::BOOL) emit_op(e->bool_val ? OpCode::OP_TRUE : OpCode::OP_FALSE, e->line);
            else emit_op(OpCode::OP_NONE, e->line);
            return;
        }
        if (auto* e = dynamic_cast<const VariableExpr*>(expr)) {
            auto it = locals_map.find(e->name);
            if (it != locals_map.end()) { emit_op(OpCode::OP_LOAD_LOCAL, e->line); emit_u16(it->second, e->line); }
            else { emit_op(OpCode::OP_LOAD_GLOBAL, e->line); emit_u16(add_name(e->name), e->line); }
            return;
        }
        if (auto* e = dynamic_cast<const ListExpr*>(expr)) {
            for (const auto& el : e->elements) compile_expr(el.get());
            emit_op(OpCode::OP_BUILD_LIST, e->line); emit_u16(static_cast<uint16_t>(e->elements.size()), e->line); return;
        }
        if (auto* e = dynamic_cast<const DictExpr*>(expr)) {
            for (const auto& [k, v] : e->entries) { compile_expr(k.get()); compile_expr(v.get()); }
            emit_op(OpCode::OP_BUILD_DICT, e->line); emit_u16(static_cast<uint16_t>(e->entries.size()), e->line); return;
        }
        if (auto* e = dynamic_cast<const IndexExpr*>(expr)) { compile_expr(e->target.get()); compile_expr(e->index.get()); emit_op(OpCode::OP_INDEX_GET, e->line); return; }
        if (auto* e = dynamic_cast<const GetAttrExpr*>(expr)) { compile_expr(e->object.get()); emit_op(OpCode::OP_GET_ATTR, e->line); emit_u16(add_name(e->name), e->line); return; }
        if (auto* e = dynamic_cast<const UnaryExpr*>(expr)) {
            compile_expr(e->right.get());
            if (e->op == TokenType::MINUS) emit_op(OpCode::OP_NEG, e->line);
            else if (e->op == TokenType::KW_MACHI) emit_op(OpCode::OP_NOT, e->line);
            else supported = false;
            return;
        }
        if (auto* e = dynamic_cast<const BinaryExpr*>(expr)) {
            if (e->op == TokenType::KW_W) { compile_expr(e->left.get()); size_t j = emit_jump(OpCode::OP_JMP_IF_FALSE_PEEK, e->line); emit_op(OpCode::OP_POP, e->line); compile_expr(e->right.get()); patch_jump(j); return; }
            if (e->op == TokenType::KW_AW) { compile_expr(e->left.get()); size_t j = emit_jump(OpCode::OP_JMP_IF_TRUE_PEEK, e->line); emit_op(OpCode::OP_POP, e->line); compile_expr(e->right.get()); patch_jump(j); return; }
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
                default: supported = false; break;
            }
            return;
        }
        if (auto* e = dynamic_cast<const CallExpr*>(expr)) {
            compile_expr(e->callee.get());
            for (const auto& a : e->args) compile_expr(a.get());
            emit_op(OpCode::OP_CALL, e->line); emit_u8(static_cast<uint8_t>(e->args.size()), e->line); return;
        }
        supported = false;
    }

    void compile_stmt(const Stmt* stmt) {
        if (!supported || !stmt) return;
        if (auto* s = dynamic_cast<const ExprStmt*>(stmt)) { compile_expr(s->expr.get()); emit_op(OpCode::OP_POP, s->line); return; }
        if (auto* s = dynamic_cast<const AssignStmt*>(stmt)) { compile_expr(s->value.get()); emit_op(OpCode::OP_STORE_LOCAL, s->line); emit_u16(get_or_add_local(s->name), s->line); return; }
        if (auto* s = dynamic_cast<const IndexAssignStmt*>(stmt)) { compile_expr(s->target.get()); compile_expr(s->index.get()); compile_expr(s->value.get()); emit_op(OpCode::OP_INDEX_SET, s->line); return; }
        if (auto* s = dynamic_cast<const SetAttrStmt*>(stmt)) { compile_expr(s->object.get()); compile_expr(s->value.get()); emit_op(OpCode::OP_SET_ATTR, s->line); emit_u16(add_name(s->name), s->line); return; }
        if (auto* s = dynamic_cast<const ReturnStmt*>(stmt)) { if (s->value) compile_expr(s->value.get()); else emit_op(OpCode::OP_NONE, s->line); emit_op(OpCode::OP_RETURN, s->line); return; }
        if (dynamic_cast<const PassStmt*>(stmt)) return;
        if (auto* s = dynamic_cast<const IfStmt*>(stmt)) {
            std::vector<size_t> ends;
            for (const auto& br : s->branches) {
                compile_expr(br.condition.get());
                size_t fj = emit_jump(OpCode::OP_JMP_IF_FALSE, s->line);
                for (const auto& st : br.body) compile_stmt(st.get());
                ends.push_back(emit_jump(OpCode::OP_JMP, s->line));
                patch_jump(fj);
            }
            for (const auto& st : s->else_body) compile_stmt(st.get());
            for (size_t ej : ends) patch_jump(ej);
            return;
        }
        if (auto* s = dynamic_cast<const WhileStmt*>(stmt)) {
            size_t ls = chunk->code.size();
            loops.push_back(LoopContext{ls, {}, {}});
            compile_expr(s->condition.get());
            size_t ej = emit_jump(OpCode::OP_JMP_IF_FALSE, s->line);
            for (const auto& st : s->body) compile_stmt(st.get());
            patch_jump_to(emit_jump(OpCode::OP_JMP, s->line), ls);
            patch_jump(ej);
            for (size_t bj : loops.back().break_jumps) patch_jump(bj);
            for (size_t cj : loops.back().continue_jumps) patch_jump_to(cj, ls);
            loops.pop_back();
            return;
        }
        if (auto* s = dynamic_cast<const ForStmt*>(stmt)) {
            auto* call = dynamic_cast<const CallExpr*>(s->iterable.get());
            auto* cv = call ? dynamic_cast<const VariableExpr*>(call->callee.get()) : nullptr;
            if (cv && cv->name == "hata" && call->args.size() == 1) {
                compile_expr(call->args[0].get());
                uint16_t vs = get_or_add_local(s->var_name), ls = alloc_temp_local();
                emit_op(OpCode::OP_FOR_HATA_INIT, s->line); emit_u16(vs, s->line); emit_u16(ls, s->line);
                size_t ej = chunk->code.size(); emit_i32(0, s->line);
                size_t lstart = chunk->code.size();
                loops.push_back(LoopContext{0, {}, {}});
                for (const auto& st : s->body) compile_stmt(st.get());
                size_t step = chunk->code.size();
                for (size_t cj : loops.back().continue_jumps) patch_jump_to(cj, step);
                emit_op(OpCode::OP_FOR_HATA_STEP, s->line); emit_u16(vs, s->line); emit_u16(ls, s->line);
                size_t bp = chunk->code.size(); emit_i32(0, s->line);
                patch_jump_to(bp, lstart); patch_jump(ej);
                for (size_t bj : loops.back().break_jumps) patch_jump(bj);
                loops.pop_back();
                return;
            }
            supported = false; return;
        }
        if (auto* s = dynamic_cast<const BreakStmt*>(stmt)) { if (loops.empty()) { supported = false; return; } loops.back().break_jumps.push_back(emit_jump(OpCode::OP_JMP, s->line)); return; }
        if (auto* s = dynamic_cast<const ContinueStmt*>(stmt)) { if (loops.empty()) { supported = false; return; } loops.back().continue_jumps.push_back(emit_jump(OpCode::OP_JMP, s->line)); return; }
        supported = false;
    }
};
}  // namespace

std::shared_ptr<BytecodeChunk> compile_func_to_bytecode(const FuncDefStmt* fn) {
    if (!fn) return nullptr;
    BytecodeCompiler comp(fn->name);
    for (const auto& p : fn->params) comp.get_or_add_local(p);
    for (const auto& st : fn->body) { comp.compile_stmt(st.get()); if (!comp.supported) return nullptr; }
    comp.emit_op(OpCode::OP_NONE, fn->line); comp.emit_op(OpCode::OP_RETURN, fn->line);
    return comp.chunk;
}

Value run_bytecode_vm(Interpreter& interp, const BytecodeChunk& chunk, const std::vector<Value>& args,
                      const std::shared_ptr<Environment>& closure, int) {
    std::vector<Value> locals(chunk.num_locals);
    for (size_t i = 0; i < args.size() && i < locals.size(); ++i) locals[i] = args[i];
    std::vector<Value> stack; stack.reserve(32);
    const uint8_t* code = chunk.code.data();
    const size_t code_len = chunk.code.size();
    size_t ip = 0;
    auto r16 = [&]() -> uint16_t { uint16_t v = code[ip] | (code[ip+1] << 8); ip += 2; return v; };
    auto r32 = [&]() -> int32_t {
        uint32_t u = code[ip] | (code[ip+1]<<8) | (code[ip+2]<<16) | (code[ip+3]<<24);
        ip += 4; return static_cast<int32_t>(u);
    };
    while (ip < code_len) {
        int line = chunk.lines[ip];
        OpCode op = static_cast<OpCode>(code[ip++]);
        switch (op) {
            case OpCode::OP_CONST: stack.push_back(chunk.constants[r16()]); break;
            case OpCode::OP_NONE: stack.emplace_back(); break;
            case OpCode::OP_TRUE: stack.emplace_back(true); break;
            case OpCode::OP_FALSE: stack.emplace_back(false); break;
            case OpCode::OP_POP: stack.pop_back(); break;
            case OpCode::OP_LOAD_LOCAL: stack.push_back(locals[r16()]); break;
            case OpCode::OP_STORE_LOCAL: locals[r16()] = std::move(stack.back()); stack.pop_back(); break;
            case OpCode::OP_LOAD_GLOBAL: stack.push_back(closure->get(chunk.names[r16()], line)); break;
            case OpCode::OP_BUILD_LIST: {
                uint16_t cnt = r16(); auto list = std::make_shared<std::vector<Value>>();
                size_t st = stack.size() - cnt;
                for (size_t i = st; i < stack.size(); ++i) list->push_back(std::move(stack[i]));
                stack.resize(st); stack.emplace_back(list); break;
            }
            case OpCode::OP_BUILD_DICT: {
                uint16_t cnt = r16(); auto dict = std::make_shared<std::unordered_map<std::string, Value>>();
                size_t st = stack.size() - static_cast<size_t>(cnt) * 2;
                for (size_t i = st; i < stack.size(); i += 2) (*dict)[std::get<std::string>(stack[i].data)] = std::move(stack[i+1]);
                stack.resize(st); stack.emplace_back(dict); break;
            }
            case OpCode::OP_INDEX_GET: {
                Value idx = std::move(stack.back()); stack.pop_back();
                Value t = std::move(stack.back()); stack.pop_back();
                if (t.is_list()) {
                    const auto& vec = *std::get<ListPtr>(t.data);
                    long long i = static_cast<long long>(std::get<double>(idx.data));
                    if (i < 0) i += vec.size();
                    stack.push_back(vec.at(static_cast<size_t>(i)));
                } else if (t.is_dict()) {
                    stack.push_back(std::get<DictPtr>(t.data)->at(std::get<std::string>(idx.data)));
                } else {
                    const auto& s = std::get<std::string>(t.data);
                    long long i = static_cast<long long>(std::get<double>(idx.data));
                    if (i < 0) i += s.size();
                    stack.emplace_back(std::string(1, s.at(static_cast<size_t>(i))));
                }
                break;
            }
            case OpCode::OP_INDEX_SET: {
                Value v = std::move(stack.back()); stack.pop_back();
                Value idx = std::move(stack.back()); stack.pop_back();
                Value t = std::move(stack.back()); stack.pop_back();
                if (t.is_list()) {
                    auto& vec = *std::get<ListPtr>(t.data);
                    long long i = static_cast<long long>(std::get<double>(idx.data));
                    if (i < 0) i += vec.size();
                    vec.at(static_cast<size_t>(i)) = std::move(v);
                } else (*std::get<DictPtr>(t.data))[std::get<std::string>(idx.data)] = std::move(v);
                break;
            }
            case OpCode::OP_GET_ATTR: {
                const std::string& an = chunk.names[r16()];
                Value obj = std::move(stack.back()); stack.pop_back();
                if (obj.is_instance()) {
                    auto inst = std::get<std::shared_ptr<LailangInstance>>(obj.data);
                    auto fit = inst->fields.find(an);
                    if (fit != inst->fields.end()) stack.push_back(fit->second);
                    else {
                        std::shared_ptr<LailangFunc> mfn;
                        for (auto c = inst->klass; c; c = c->superclass) { auto mit = c->methods.find(an); if (mit != c->methods.end()) { mfn = mit->second; break; } }
                        if (!mfn) throw RuntimeError("Khassiya '" + an + "' ma kaynach", line);
                        auto b = std::make_shared<LailangFunc>(*mfn); b->bound_self = std::make_shared<Value>(obj);
                        stack.emplace_back(b);
                    }
                } else stack.push_back(std::get<DictPtr>(obj.data)->at(an));
                break;
            }
            case OpCode::OP_SET_ATTR: {
                const std::string& an = chunk.names[r16()];
                Value v = std::move(stack.back()); stack.pop_back();
                Value obj = std::move(stack.back()); stack.pop_back();
                std::get<std::shared_ptr<LailangInstance>>(obj.data)->fields[an] = std::move(v);
                break;
            }
            case OpCode::OP_ADD: {
                Value r = std::move(stack.back()); stack.pop_back(); Value& l = stack.back();
                if (l.is_number() && r.is_number()) l = Value(std::get<double>(l.data) + std::get<double>(r.data));
                else if (l.is_string() && r.is_string()) l = Value(std::get<std::string>(l.data) + std::get<std::string>(r.data));
                else {
                    auto out = std::make_shared<std::vector<Value>>(*std::get<ListPtr>(l.data));
                    const auto& rv = *std::get<ListPtr>(r.data);
                    out->insert(out->end(), rv.begin(), rv.end()); l = Value(out);
                }
                break;
            }
            case OpCode::OP_SUB: { Value r = std::move(stack.back()); stack.pop_back(); stack.back() = Value(std::get<double>(stack.back().data) - std::get<double>(r.data)); break; }
            case OpCode::OP_MUL: { Value r = std::move(stack.back()); stack.pop_back(); stack.back() = Value(std::get<double>(stack.back().data) * std::get<double>(r.data)); break; }
            case OpCode::OP_DIV: { Value r = std::move(stack.back()); stack.pop_back(); stack.back() = Value(std::get<double>(stack.back().data) / std::get<double>(r.data)); break; }
            case OpCode::OP_MOD: { Value r = std::move(stack.back()); stack.pop_back(); stack.back() = Value(static_cast<double>(static_cast<long long>(std::get<double>(stack.back().data)) % static_cast<long long>(std::get<double>(r.data)))); break; }
            case OpCode::OP_NEG: stack.back() = Value(-std::get<double>(stack.back().data)); break;
            case OpCode::OP_NOT: stack.back() = Value(!stack.back().is_truthy()); break;
            case OpCode::OP_EQ: { Value r = std::move(stack.back()); stack.pop_back(); Value& l = stack.back(); bool eq = (l.is_number()&&r.is_number()) ? std::get<double>(l.data)==std::get<double>(r.data) : l.to_string()==r.to_string(); l = Value(eq); break; }
            case OpCode::OP_NEQ: { Value r = std::move(stack.back()); stack.pop_back(); Value& l = stack.back(); bool eq = (l.is_number()&&r.is_number()) ? std::get<double>(l.data)==std::get<double>(r.data) : l.to_string()==r.to_string(); l = Value(!eq); break; }
            case OpCode::OP_LT: { Value r = std::move(stack.back()); stack.pop_back(); stack.back() = Value(std::get<double>(stack.back().data) < std::get<double>(r.data)); break; }
            case OpCode::OP_LTE: { Value r = std::move(stack.back()); stack.pop_back(); stack.back() = Value(std::get<double>(stack.back().data) <= std::get<double>(r.data)); break; }
            case OpCode::OP_GT: { Value r = std::move(stack.back()); stack.pop_back(); stack.back() = Value(std::get<double>(stack.back().data) > std::get<double>(r.data)); break; }
            case OpCode::OP_GTE: { Value r = std::move(stack.back()); stack.pop_back(); stack.back() = Value(std::get<double>(stack.back().data) >= std::get<double>(r.data)); break; }
            case OpCode::OP_JMP: ip = static_cast<size_t>(static_cast<int64_t>(ip) + r32()); break;
            case OpCode::OP_JMP_IF_FALSE: { int32_t off = r32(); bool c = stack.back().is_truthy(); stack.pop_back(); if (!c) ip = static_cast<size_t>(static_cast<int64_t>(ip) + off); break; }
            case OpCode::OP_JMP_IF_TRUE_PEEK: { int32_t off = r32(); if (stack.back().is_truthy()) ip = static_cast<size_t>(static_cast<int64_t>(ip) + off); break; }
            case OpCode::OP_JMP_IF_FALSE_PEEK: { int32_t off = r32(); if (!stack.back().is_truthy()) ip = static_cast<size_t>(static_cast<int64_t>(ip) + off); break; }
            case OpCode::OP_FOR_HATA_INIT: {
                uint16_t vs = r16(), ls = r16(); int32_t ex = r32();
                double n = std::get<double>(stack.back().data); stack.pop_back();
                locals[vs] = Value(0.0); locals[ls] = Value(n);
                if (0.0 >= n) ip = static_cast<size_t>(static_cast<int64_t>(ip) + ex);
                break;
            }
            case OpCode::OP_FOR_HATA_STEP: {
                uint16_t vs = r16(), ls = r16(); int32_t lp = r32();
                double cur = std::get<double>(locals[vs].data) + 1.0;
                if (cur < std::get<double>(locals[ls].data)) { locals[vs] = Value(cur); ip = static_cast<size_t>(static_cast<int64_t>(ip) + lp); }
                break;
            }
            case OpCode::OP_CALL: {
                uint8_t argc = code[ip++]; std::vector<Value> cargs(argc);
                size_t b = stack.size() - argc;
                for (uint8_t i = 0; i < argc; ++i) cargs[i] = std::move(stack[b+i]);
                stack.resize(b); Value callee = std::move(stack.back()); stack.pop_back();
                stack.push_back(interp.call_value(callee, cargs, line));
                break;
            }
            case OpCode::OP_RETURN: return std::move(stack.back());
        }
    }
    return Value();
}
}  // namespace lailang
