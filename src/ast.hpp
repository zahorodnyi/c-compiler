#pragma once

#include <cstdint>
#include <iosfwd>
#include <memory>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace cc {

template <class... Ts>
struct Overloaded : Ts... {
    using Ts::operator()...;
};

template <class... Ts>
Overloaded(Ts...) -> Overloaded<Ts...>;

struct SourceLoc {
    int line = 1;
    int col = 1;
};

enum class Type {
    Int,
    Void,
};

enum class UnaryOp {
    Neg,
    Not,
};

enum class BinaryOp {
    Add,
    Sub,
    Mul,
    Div,
    Mod,
    Eq,
    Ne,
    Lt,
    Le,
    Gt,
    Ge,
    And,
    Or,
};

struct Expr;
struct Stmt;

using ExprPtr = std::unique_ptr<Expr>;
using StmtPtr = std::unique_ptr<Stmt>;

struct IntLit {
    std::int64_t value;
};

struct StrLit {
    std::string value;
};

struct VarExpr {
    std::string name;
};

struct AssignExpr {
    std::string name;
    ExprPtr value;
};

struct IncDecExpr {
    std::string name;
    bool is_inc;
    bool is_postfix;
};

struct UnaryExpr {
    UnaryOp op;
    ExprPtr operand;
};

struct BinaryExpr {
    BinaryOp op;
    ExprPtr lhs;
    ExprPtr rhs;
};

struct CallExpr {
    std::string callee;
    std::vector<ExprPtr> args;
};

struct Expr {
    using Node = std::variant<
        IntLit,
        StrLit,
        VarExpr,
        AssignExpr,
        IncDecExpr,
        UnaryExpr,
        BinaryExpr,
        CallExpr>;

    SourceLoc loc;
    Node node;
};

struct BlockStmt {
    std::vector<StmtPtr> stmts;
};

struct VarDeclStmt {
    Type type;
    std::string name;
    ExprPtr init;
};

struct IfStmt {
    ExprPtr cond;
    StmtPtr then_branch;
    StmtPtr else_branch;
};

struct WhileStmt {
    ExprPtr cond;
    StmtPtr body;
};

struct ForStmt {
    StmtPtr init;
    ExprPtr cond;
    ExprPtr step;
    StmtPtr body;
};

struct ReturnStmt {
    ExprPtr value;
};

struct ExprStmt {
    ExprPtr expr;
};

struct Stmt {
    using Node = std::variant<
        BlockStmt,
        VarDeclStmt,
        IfStmt,
        WhileStmt,
        ForStmt,
        ReturnStmt,
        ExprStmt>;

    SourceLoc loc;
    Node node;
};

struct Param {
    Type type;
    std::string name;
    SourceLoc loc;
};

struct FunctionDecl {
    Type return_type;
    std::string name;
    std::vector<Param> params;
    std::vector<StmtPtr> body;
    SourceLoc loc;
};

struct Program {
    std::vector<FunctionDecl> functions;
};

std::string_view type_name(Type type);
std::string_view unary_op_str(UnaryOp op);
std::string_view binary_op_str(BinaryOp op);

void dump_ast_text(const Program& program, std::ostream& out);
void dump_ast_json(const Program& program, std::ostream& out);

} // namespace cc
