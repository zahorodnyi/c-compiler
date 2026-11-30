#include "sema.hpp"
#include "scope.hpp"

#include <format>
#include <unordered_map>

namespace cc {

namespace {

enum class ValueType {
    Int,
    Void,
    String,
    Error,
};

struct FunctionSig {
    Type return_type;
    std::size_t arity;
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
    ScopeStack<Type> scopes_;
    Type current_return_type_ = Type::Int;
    std::string current_func_name_;
    std::vector<std::string> errors_;

    void report(SourceLoc loc, std::string_view msg) {
        errors_.push_back(std::format("{}:{}:{}: error: {}", filename_, loc.line, loc.col, msg));
    }

    void declare_var(const std::string& name, Type type, SourceLoc loc) {
        if (!scopes_.declare(name, type)) {
            report(loc, std::format("redefinition of '{}'", name));
        }
    }

    static bool is_zero_literal(const Expr& expr) {
        if (const auto* lit = std::get_if<IntLit>(&expr.node)) {
            return lit->value == 0;
        }
        if (const auto* un = std::get_if<UnaryExpr>(&expr.node)) {
            return un->op == UnaryOp::Neg && is_zero_literal(*un->operand);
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
            if (!functions_.emplace(fn.name, FunctionSig{fn.return_type, fn.params.size()}).second) {
                report(fn.loc, std::format("redefinition of function '{}'", fn.name));
                continue;
            }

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

        scopes_.push();
        for (const auto& param : fn.params) {
            if (param.type == Type::Void) {
                report(param.loc, std::format("parameter '{}' cannot have type 'void'", param.name));
            } else {
                declare_var(param.name, param.type, param.loc);
            }
        }

        for (const auto& stmt : fn.body) {
            check_stmt(*stmt);
        }
        scopes_.pop();
    }

    void check_stmt(const Stmt& stmt) {
        std::visit(
            Overloaded{
                [&](const BlockStmt& n) {
                    scopes_.push();
                    for (const auto& s : n.stmts) {
                        check_stmt(*s);
                    }
                    scopes_.pop();
                },
                [&](const VarDeclStmt& n) {
                    if (n.type == Type::Void) {
                        report(stmt.loc, std::format("variable '{}' cannot have type 'void'", n.name));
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
                    scopes_.push();
                    if (n.init) check_stmt(*n.init);
                    if (n.cond) expect_int(*n.cond, "'for' condition");
                    if (n.step) check_expr(*n.step);
                    check_stmt(*n.body);
                    scopes_.pop();
                },
                [&](const ReturnStmt& n) {
                    if (current_return_type_ == Type::Void) {
                        if (n.value) {
                            report(stmt.loc, std::format("void function '{}' should not return a value", current_func_name_));
                        }
                    } else if (!n.value) {
                        report(stmt.loc, std::format("non-void function '{}' must return a value", current_func_name_));
                    } else {
                        expect_int(*n.value, "return value");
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
            report(expr.loc, std::format("cannot use 'void' value in {}", context));
        } else if (t == ValueType::String) {
            report(expr.loc, std::format("unexpected string literal in {}", context));
        }
    }

    ValueType check_printf(const CallExpr& n, SourceLoc loc) {
        if (n.args.empty()) {
            report(loc, "'printf' requires a format string");
            return ValueType::Error;
        }
        const auto* fmt_lit = std::get_if<StrLit>(&n.args[0]->node);
        if (!fmt_lit) {
            report(n.args[0]->loc, "first argument to 'printf' must be a string literal");
            return ValueType::Error;
        }
        for (std::size_t i = 1; i < n.args.size(); ++i) {
            expect_int(*n.args[i], "'printf' argument");
        }

        const std::string& fmt = fmt_lit->value;
        std::size_t spec_count = 0;
        bool fmt_ok = true;

        for (std::size_t i = 0; i < fmt.size() && fmt[i] != '\0'; ++i) {
            if (fmt[i] != '%') continue;
            if (i + 1 < fmt.size() && fmt[i + 1] == '%') {
                ++i;
                continue;
            }
            ++i;
            while (i < fmt.size() && std::string_view("-+ 0#").contains(fmt[i])) ++i;
            while (i < fmt.size() && fmt[i] >= '0' && fmt[i] <= '9') ++i;
            if (i < fmt.size() && fmt[i] == '.') {
                ++i;
                while (i < fmt.size() && fmt[i] >= '0' && fmt[i] <= '9') ++i;
            }
            if (i >= fmt.size() || fmt[i] == '\0') {
                report(n.args[0]->loc, "incomplete format specifier in 'printf'");
                fmt_ok = false;
                break;
            }
            if (!std::string_view("diuxXoc").contains(fmt[i])) {
                report(n.args[0]->loc, std::format("unsupported format specifier '%{}' in 'printf'", fmt[i]));
                fmt_ok = false;
                continue;
            }
            ++spec_count;
        }

        if (fmt_ok && spec_count != n.args.size() - 1) {
            report(loc, std::format(
                "'printf' format expects {} argument(s), got {}",
                spec_count, n.args.size() - 1));
        }
        return ValueType::Int;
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
                    if (!scopes_.lookup(n.name)) {
                        report(expr.loc, std::format("use of undeclared identifier '{}'", n.name));
                        return ValueType::Error;
                    }
                    return ValueType::Int;
                },
                [&](const AssignExpr& n) -> ValueType {
                    bool declared = scopes_.lookup(n.name) != nullptr;
                    if (!declared) {
                        report(expr.loc, std::format("use of undeclared identifier '{}'", n.name));
                    }
                    expect_int(*n.value, "assignment");
                    return declared ? ValueType::Int : ValueType::Error;
                },
                [&](const IncDecExpr& n) -> ValueType {
                    if (!scopes_.lookup(n.name)) {
                        report(expr.loc, std::format("use of undeclared identifier '{}'", n.name));
                        return ValueType::Error;
                    }
                    return ValueType::Int;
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
                        return check_printf(n, expr.loc);
                    }

                    auto it = functions_.find(n.callee);
                    if (it == functions_.end()) {
                        report(expr.loc, std::format("call to undeclared function '{}'", n.callee));
                        for (const auto& arg : n.args) {
                            check_expr(*arg);
                        }
                        return ValueType::Error;
                    }

                    const auto& sig = it->second;
                    if (n.args.size() != sig.arity) {
                        report(expr.loc, std::format(
                            "function '{}' expects {} argument(s), got {}",
                            n.callee, sig.arity, n.args.size()));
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
