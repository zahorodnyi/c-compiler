#include "interp.hpp"
#include "scope.hpp"

#include <algorithm>
#include <cstdio>
#include <format>
#include <ostream>
#include <stdexcept>
#include <unordered_map>

namespace cc {

namespace {

struct RuntimeError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

struct Frame {
    ScopeStack<std::int32_t> scopes;
    bool returned = false;
    std::int32_t return_value = 0;
};

class Interpreter {
public:
    Interpreter(const Program& program, std::string_view filename, std::ostream& out)
        : filename_(filename), out_(out) {
        for (const auto& fn : program.functions) {
            functions_.emplace(fn.name, &fn);
        }
    }

    int run() {
        return call_function(*functions_.at("main"), {});
    }

private:
    std::string_view filename_;
    std::ostream& out_;
    std::unordered_map<std::string, const FunctionDecl*> functions_;

    [[noreturn]] void fail(SourceLoc loc, std::string_view msg) const {
        throw RuntimeError(std::format("{}:{}:{}: runtime error: {}", filename_, loc.line, loc.col, msg));
    }

    std::int32_t call_function(const FunctionDecl& fn, const std::vector<std::int32_t>& args) {
        Frame frame;
        frame.scopes.push();
        for (std::size_t i = 0; i < fn.params.size(); ++i) {
            frame.scopes.declare(fn.params[i].name, args[i]);
        }

        for (const auto& stmt : fn.body) {
            exec_stmt(*stmt, frame);
            if (frame.returned) {
                break;
            }
        }
        return frame.return_value;
    }

    void exec_stmt(const Stmt& stmt, Frame& frame) {
        if (frame.returned) {
            return;
        }

        std::visit(
            Overloaded{
                [&](const BlockStmt& n) {
                    frame.scopes.push();
                    for (const auto& s : n.stmts) {
                        exec_stmt(*s, frame);
                        if (frame.returned) break;
                    }
                    frame.scopes.pop();
                },
                [&](const VarDeclStmt& n) {
                    std::int32_t val = n.init ? eval_expr(*n.init, frame) : 0;
                    frame.scopes.declare(n.name, val);
                },
                [&](const IfStmt& n) {
                    if (eval_expr(*n.cond, frame) != 0) {
                        exec_stmt(*n.then_branch, frame);
                    } else if (n.else_branch) {
                        exec_stmt(*n.else_branch, frame);
                    }
                },
                [&](const WhileStmt& n) {
                    while (!frame.returned && eval_expr(*n.cond, frame) != 0) {
                        exec_stmt(*n.body, frame);
                    }
                },
                [&](const ForStmt& n) {
                    frame.scopes.push();
                    if (n.init) {
                        exec_stmt(*n.init, frame);
                    }
                    while (!frame.returned) {
                        if (n.cond && eval_expr(*n.cond, frame) == 0) {
                            break;
                        }
                        exec_stmt(*n.body, frame);
                        if (frame.returned) {
                            break;
                        }
                        if (n.step) {
                            eval_expr(*n.step, frame);
                        }
                    }
                    frame.scopes.pop();
                },
                [&](const ReturnStmt& n) {
                    frame.return_value = n.value ? eval_expr(*n.value, frame) : 0;
                    frame.returned = true;
                },
                [&](const ExprStmt& n) {
                    if (n.expr) {
                        eval_expr(*n.expr, frame);
                    }
                },
            },
            stmt.node);
    }

    std::int32_t eval_printf(const CallExpr& call, Frame& frame) {
        const auto& fmt = std::get<StrLit>(call.args[0]->node).value;
        std::vector<std::int32_t> vals;
        vals.reserve(call.args.size() - 1);
        for (std::size_t i = 1; i < call.args.size(); ++i) {
            vals.push_back(eval_expr(*call.args[i], frame));
        }

        std::string rendered;
        std::size_t arg_idx = 0;

        for (std::size_t i = 0; i < fmt.size() && fmt[i] != '\0'; ++i) {
            if (fmt[i] != '%') {
                rendered += fmt[i];
                continue;
            }
            if (i + 1 < fmt.size() && fmt[i + 1] == '%') {
                rendered += '%';
                ++i;
                continue;
            }

            std::size_t start = i++;
            while (i < fmt.size() && std::string_view("-+ 0#").contains(fmt[i])) ++i;
            while (i < fmt.size() && fmt[i] >= '0' && fmt[i] <= '9') ++i;
            if (i < fmt.size() && fmt[i] == '.') {
                ++i;
                while (i < fmt.size() && fmt[i] >= '0' && fmt[i] <= '9') ++i;
            }

            char conv = fmt[i];
            std::string spec = fmt.substr(start, i - start + 1);
            std::int32_t v = vals[arg_idx++];
            char buf[128];

            int len = (conv == 'u' || conv == 'x' || conv == 'X' || conv == 'o')
                          ? std::snprintf(buf, sizeof(buf), spec.c_str(), static_cast<std::uint32_t>(v))
                          : std::snprintf(buf, sizeof(buf), spec.c_str(), v);
            if (len > 0) {
                rendered.append(buf, std::min<std::size_t>(static_cast<std::size_t>(len), sizeof(buf) - 1));
            }
        }

        out_ << rendered;
        out_.flush();
        return static_cast<std::int32_t>(rendered.size());
    }

    std::int32_t eval_expr(const Expr& expr, Frame& frame) {
        return std::visit(
            Overloaded{
                [&](const IntLit& n) -> std::int32_t {
                    return static_cast<std::int32_t>(n.value);
                },
                [&](const StrLit&) -> std::int32_t {
                    return 0;
                },
                [&](const VarExpr& n) -> std::int32_t {
                    return *frame.scopes.lookup(n.name);
                },
                [&](const AssignExpr& n) -> std::int32_t {
                    std::int32_t val = eval_expr(*n.value, frame);
                    *frame.scopes.lookup(n.name) = val;
                    return val;
                },
                [&](const IncDecExpr& n) -> std::int32_t {
                    std::int32_t& slot = *frame.scopes.lookup(n.name);
                    std::int32_t old_val = slot;
                    slot = static_cast<std::int32_t>(
                        static_cast<std::int64_t>(old_val) + (n.is_inc ? 1 : -1));
                    return n.is_postfix ? old_val : slot;
                },
                [&](const UnaryExpr& n) -> std::int32_t {
                    std::int32_t v = eval_expr(*n.operand, frame);
                    switch (n.op) {
                        case UnaryOp::Neg: return static_cast<std::int32_t>(-static_cast<std::int64_t>(v));
                        case UnaryOp::Not: return v == 0 ? 1 : 0;
                    }
                    return 0;
                },
                [&](const BinaryExpr& n) -> std::int32_t {
                    if (n.op == BinaryOp::And) {
                        return (eval_expr(*n.lhs, frame) != 0 && eval_expr(*n.rhs, frame) != 0) ? 1 : 0;
                    }
                    if (n.op == BinaryOp::Or) {
                        return (eval_expr(*n.lhs, frame) != 0 || eval_expr(*n.rhs, frame) != 0) ? 1 : 0;
                    }

                    std::int64_t lhs = eval_expr(*n.lhs, frame);
                    std::int64_t rhs = eval_expr(*n.rhs, frame);

                    switch (n.op) {
                        case BinaryOp::Add: return static_cast<std::int32_t>(lhs + rhs);
                        case BinaryOp::Sub: return static_cast<std::int32_t>(lhs - rhs);
                        case BinaryOp::Mul: return static_cast<std::int32_t>(lhs * rhs);
                        case BinaryOp::Div:
                            if (rhs == 0) fail(expr.loc, "division by zero");
                            return static_cast<std::int32_t>(lhs / rhs);
                        case BinaryOp::Mod:
                            if (rhs == 0) fail(expr.loc, "division by zero");
                            return static_cast<std::int32_t>(lhs % rhs);
                        case BinaryOp::Eq:  return lhs == rhs ? 1 : 0;
                        case BinaryOp::Ne:  return lhs != rhs ? 1 : 0;
                        case BinaryOp::Lt:  return lhs < rhs ? 1 : 0;
                        case BinaryOp::Le:  return lhs <= rhs ? 1 : 0;
                        case BinaryOp::Gt:  return lhs > rhs ? 1 : 0;
                        case BinaryOp::Ge:  return lhs >= rhs ? 1 : 0;
                        case BinaryOp::And:
                        case BinaryOp::Or:  break;
                    }
                    return 0;
                },
                [&](const CallExpr& n) -> std::int32_t {
                    if (n.callee == "printf") {
                        return eval_printf(n, frame);
                    }
                    std::vector<std::int32_t> args;
                    args.reserve(n.args.size());
                    for (const auto& arg : n.args) {
                        args.push_back(eval_expr(*arg, frame));
                    }
                    return call_function(*functions_.at(n.callee), args);
                },
            },
            expr.node);
    }
};

} // namespace

std::expected<int, std::string> run_program(
    const Program& program,
    std::string_view filename,
    std::ostream& out) {
    try {
        Interpreter interp(program, filename, out);
        return interp.run();
    } catch (const RuntimeError& err) {
        return std::unexpected(err.what());
    }
}

} // namespace cc
