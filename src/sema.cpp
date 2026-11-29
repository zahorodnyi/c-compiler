#include "sema.hpp"

#include <sstream>
#include <unordered_map>

namespace cc {

namespace {

template <class... Ts>
struct Overloaded : Ts... {
    using Ts::operator()...;
};

template <class... Ts>
Overloaded(Ts...) -> Overloaded<Ts...>;

enum class ValueType {
    Int,
    Void,
    String,
    Error,
};

struct FunctionSig {
    Type return_type;
    std::vector<Type> param_types;
};

class SemanticAnalyzer {
public:
    explicit SemanticAnalyzer(std::string_view filename) : filename_(filename) {}

    std::vector<std::string> analyze(const Program& program) {
        register_functions(program);
        for (const auto& fn : program.functions) {
            check_function(fn);
        }
        return std::move(errors_);
    }

private:
    std::string_view filename_;
    std::unordered_map<std::string, FunctionSig> functions_;
    std::vector<std::unordered_map<std::string, Type>> scopes_;
    Type current_return_type_ = Type::Int;
    std::string current_func_name_;
    std::vector<std::string> errors_;

    void report(SourceLoc loc, std::string_view msg) {
        std::ostringstream oss;
        oss << filename_ << ":" << loc.line << ":" << loc.col << ": error: " << msg;
        errors_.push_back(oss.str());
    }

    void push_scope() { scopes_.emplace_back(); }
    void pop_scope() { scopes_.pop_back(); }

    bool declare_var(const std::string& name, Type type, SourceLoc loc) {
        auto& current = scopes_.back();
        if (current.contains(name)) {
            report(loc, "redefinition of '" + name + "'");
            return false;
        }
        current.emplace(name, type);
        return true;
    }

    const Type* lookup_var(const std::string& name) const {
        for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
            if (auto found = it->find(name); found != it->end()) {
                return &found->second;
            }
        }
        return nullptr;
    }

    static bool is_zero_literal(const Expr& expr) {
        if (const auto* lit = std::get_if<IntLit>(&expr.node)) {
            return lit->value == 0;
        }
        if (const auto* un = std::get_if<UnaryExpr>(&expr.node)) {
            if (un->op == UnaryOp::Neg) {
                return is_zero_literal(*un->operand);
            }
        }
        return false;
    }

    void register_functions(const Program& program) {
        bool has_main = false;

        for (const auto& fn : program.functions) {
            if (fn.name == "printf") {
                report(fn.loc, "'printf' is a reserved built-in function");
                continue;
            }
            if (functions_.contains(fn.name)) {
                report(fn.loc, "redefinition of function '" + fn.name + "'");
                continue;
            }

            std::vector<Type> params;
            params.reserve(fn.params.size());
            for (const auto& p : fn.params) {
                params.push_back(p.type);
            }
            functions_.emplace(fn.name, FunctionSig{fn.return_type, std::move(params)});

            if (fn.name == "main") {
                has_main = true;
                if (fn.return_type != Type::Int) {
                    report(fn.loc, "'main' must return 'int'");
                }
                if (!fn.params.empty()) {
                    report(fn.loc, "'main' must take no parameters");
                }
            }
        }

        if (!has_main) {
            SourceLoc loc = program.functions.empty() ? SourceLoc{1, 1} : program.functions.back().loc;
            report(loc, "missing entry point 'int main()'");
        }
    }

    void check_function(const FunctionDecl& fn) {
        current_return_type_ = fn.return_type;
        current_func_name_ = fn.name;

        push_scope();
        for (const auto& param : fn.params) {
            if (param.type == Type::Void) {
                report(param.loc, "parameter '" + param.name + "' cannot have type 'void'");
            } else {
                declare_var(param.name, param.type, param.loc);
            }
        }

        for (const auto& stmt : fn.body) {
            check_stmt(*stmt);
        }
        pop_scope();
    }

    void check_stmt(const Stmt& stmt) {
        std::visit(
            Overloaded{
                [&](const BlockStmt& n) {
                    push_scope();
                    for (const auto& s : n.stmts) {
                        check_stmt(*s);
                    }
                    pop_scope();
                },
                [&](const VarDeclStmt& n) {
                    if (n.type == Type::Void) {
                        report(stmt.loc, "variable '" + n.name + "' cannot have type 'void'");
                        return;
                    }
                    if (n.init) {
                        expect_int(*n.init, "variable initializer");
                    }
                    declare_var(n.name, n.type, stmt.loc);
                },
                [&](const IfStmt& n) {
                    expect_int(*n.cond, "'if' condition");
                    check_stmt(*n.then_branch);
                    if (n.else_branch) {
                        check_stmt(*n.else_branch);
                    }
                },
                [&](const WhileStmt& n) {
                    expect_int(*n.cond, "'while' condition");
                    check_stmt(*n.body);
                },
                [&](const ForStmt& n) {
                    push_scope();
                    if (n.init) check_stmt(*n.init);
                    if (n.cond) expect_int(*n.cond, "'for' condition");
                    if (n.step) check_expr(*n.step);
                    check_stmt(*n.body);
                    pop_scope();
                },
                [&](const ReturnStmt& n) {
                    if (current_return_type_ == Type::Void) {
                        if (n.value) {
                            report(stmt.loc, "void function '" + current_func_name_ + "' should not return a value");
                        }
                    } else {
                        if (!n.value) {
                            report(stmt.loc, "non-void function '" + current_func_name_ + "' must return a value");
                        } else {
                            expect_int(*n.value, "return value");
                        }
                    }
                },
                [&](const ExprStmt& n) {
                    if (n.expr) {
                        check_expr(*n.expr);
                    }
                },
            },
            stmt.node);
    }

    void expect_int(const Expr& expr, std::string_view context) {
        ValueType t = check_expr(expr);
        if (t == ValueType::Void) {
            report(expr.loc, "cannot use 'void' value in " + std::string(context));
        } else if (t == ValueType::String) {
            report(expr.loc, "unexpected string literal in " + std::string(context));
        }
    }

    ValueType check_expr(const Expr& expr) {
        return std::visit(
            Overloaded{
                [&](const IntLit&) -> ValueType {
                    return ValueType::Int;
                },
                [&](const StrLit&) -> ValueType {
                    return ValueType::String;
                },
                [&](const VarExpr& n) -> ValueType {
                    if (!lookup_var(n.name)) {
                        report(expr.loc, "use of undeclared identifier '" + n.name + "'");
                        return ValueType::Error;
                    }
                    return ValueType::Int;
                },
                [&](const AssignExpr& n) -> ValueType {
                    const Type* var_type = lookup_var(n.name);
                    if (!var_type) {
                        report(expr.loc, "use of undeclared identifier '" + n.name + "'");
                    }
                    expect_int(*n.value, "assignment");
                    return var_type ? ValueType::Int : ValueType::Error;
                },
                [&](const UnaryExpr& n) -> ValueType {
                    expect_int(*n.operand, "unary expression");
                    return ValueType::Int;
                },
                [&](const BinaryExpr& n) -> ValueType {
                    expect_int(*n.lhs, "binary expression");
                    expect_int(*n.rhs, "binary expression");
                    if ((n.op == BinaryOp::Div || n.op == BinaryOp::Mod) && is_zero_literal(*n.rhs)) {
                        report(expr.loc, "division by zero");
                    }
                    return ValueType::Int;
                },
                [&](const CallExpr& n) -> ValueType {
                    if (n.callee == "printf") {
                        if (n.args.empty()) {
                            report(expr.loc, "'printf' requires a format string");
                            return ValueType::Error;
                        }
                        if (!std::holds_alternative<StrLit>(n.args[0]->node)) {
                            report(n.args[0]->loc, "first argument to 'printf' must be a string literal");
                            return ValueType::Error;
                        }
                        for (std::size_t i = 1; i < n.args.size(); ++i) {
                            expect_int(*n.args[i], "'printf' argument");
                        }
                        return ValueType::Int;
                    }

                    auto it = functions_.find(n.callee);
                    if (it == functions_.end()) {
                        report(expr.loc, "call to undeclared function '" + n.callee + "'");
                        for (const auto& arg : n.args) {
                            check_expr(*arg);
                        }
                        return ValueType::Error;
                    }

                    const auto& sig = it->second;
                    if (n.args.size() != sig.param_types.size()) {
                        std::ostringstream oss;
                        oss << "function '" << n.callee << "' expects " << sig.param_types.size()
                            << " argument(s), got " << n.args.size();
                        report(expr.loc, oss.str());
                    }

                    for (const auto& arg : n.args) {
                        expect_int(*arg, "function argument");
                    }

                    return sig.return_type == Type::Void ? ValueType::Void : ValueType::Int;
                },
            },
            expr.node);
    }
};

} // namespace

std::vector<std::string> check_semantics(const Program& program, std::string_view filename) {
    SemanticAnalyzer analyzer(filename);
    return analyzer.analyze(program);
}

} // namespace cc
