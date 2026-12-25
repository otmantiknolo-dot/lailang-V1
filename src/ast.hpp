#pragma once
#include "token.hpp"
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace lailang {

struct Expr {
    int line = 0;
    virtual ~Expr() = default;
};

struct Stmt {
    int line = 0;
    virtual ~Stmt() = default;
};

using ExprPtr = std::unique_ptr<Expr>;
using StmtPtr = std::unique_ptr<Stmt>;

struct LiteralExpr : Expr {
    enum class Kind { NUMBER, STRING, BOOL, NONE };
    Kind kind;
    double num_val = 0.0;
    std::string str_val;
    bool bool_val = false;
};

struct VariableExpr : Expr {
    std::string name;
};

struct ListExpr : Expr {
    std::vector<ExprPtr> elements;
};

struct DictExpr : Expr {
    std::vector<std::pair<ExprPtr, ExprPtr>> entries;
};

struct IndexExpr : Expr {
    ExprPtr target;
    ExprPtr index;
};

struct GetAttrExpr : Expr {
    ExprPtr object;
    std::string name;
};

struct UnaryExpr : Expr {
    TokenType op;
    ExprPtr right;
};

struct BinaryExpr : Expr {
    ExprPtr left;
    TokenType op;
    ExprPtr right;
};

struct CallExpr : Expr {
    ExprPtr callee;
    std::vector<ExprPtr> args;
    std::vector<std::pair<std::string, ExprPtr>> kwargs;
};

struct ExprStmt : Stmt {
    ExprPtr expr;
};

struct AssignStmt : Stmt {
    std::string name;
    ExprPtr value;
};

struct IndexAssignStmt : Stmt {
    ExprPtr target;
    ExprPtr index;
    ExprPtr value;
};

struct SetAttrStmt : Stmt {
    ExprPtr object;
    std::string name;
    ExprPtr value;
};

struct IfBranch {
    ExprPtr condition;
    std::vector<StmtPtr> body;
};

struct IfStmt : Stmt {
    std::vector<IfBranch> branches;
    std::vector<StmtPtr> else_body;
};

struct WhileStmt : Stmt {
    ExprPtr condition;
    std::vector<StmtPtr> body;
};

struct ForStmt : Stmt {
    std::string var_name;
    ExprPtr iterable;
    std::vector<StmtPtr> body;
};

struct FuncDefStmt : Stmt {
    std::string name;
    std::vector<std::string> params;
    std::vector<ExprPtr> defaults;  // parallel to params, nullptr = required
    std::string vararg;             // *args name, empty if none
    std::string kwarg;              // **kwargs name, empty if none
    std::vector<StmtPtr> body;
};

struct ClassDefStmt : Stmt {
    std::string name;
    std::string parent_name;
    std::vector<std::unique_ptr<FuncDefStmt>> methods;
};

struct ReturnStmt : Stmt {
    ExprPtr value;
};

struct BreakStmt : Stmt {};
struct ContinueStmt : Stmt {};
struct PassStmt : Stmt {};

struct RaiseStmt : Stmt {
    ExprPtr message;
};

struct TryStmt : Stmt {
    std::vector<StmtPtr> try_body;
    std::string err_var;
    std::vector<StmtPtr> catch_body;
};

struct ImportStmt : Stmt {
    std::string module_name;
    std::string alias;
    std::vector<std::string> items;  // non-empty for 'mn mod jib a, b'
};

}  // namespace lailang
