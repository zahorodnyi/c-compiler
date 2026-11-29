#include "interp.hpp"

#include <cstdio>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <unordered_map>

namespace cc {

namespace {

template <class... Ts>
struct Overloaded : Ts... {
    using Ts::operator()...;
};

template <class... Ts>
Overloaded(Ts...) -> Overloaded<Ts...>;

struct RuntimeError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

struct Frame {
    std::vector<std::unordered_map<std::string, std::int64_t>> scopes;
    bool returned = false;
    std::int64_t return_value = 0;

    void push_scope() { scopes.emplace_back(); }
    void pop_scope() { scopes.pop_back(); }

    void declare(const std::string& name, std::int64_t val) {
        scopes.back()[name] = val;
    }

    std::int64_t* lookup(const std::string& name) {
        for (auto it = scopes.rbegin(); it != scopes.rend(); ++it) {
            if (auto found = it->find(name); found != it->end()) {
                return &found->second;
            }
        }
        return nullptr;
    }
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
        auto it = functions_.find("main");
        if (it == functions_.end()) {
            throw RuntimeError(std::string(filename_) + ":1:1: runtime error: missing 'main'");
        }
        std::int64_t rc = call_function(*it->second, {});
        return static_cast<int>(rc);
    }

private:
    std::string_view filename_;
    std::ostream& out_;
    std::unordered_map<std::string, const FunctionDecl*> functions_;

    [[noreturn]] void fail(SourceLoc loc, std::string_view msg) const {
        std::ostringstream oss;
        oss << filename_ << ":" << loc.line << ":" << loc.col << ": runtime error: " << msg;
        throw RuntimeError(oss.str());
    }

    std::int64_t call_function(const FunctionDecl& fn, const std::vector<std::int64_t>& args) {
        Frame frame;
        frame.push_scope();
        for (std::size_t i = 0; i < fn.params.size(); ++i) {
            frame.declare(fn.params[i].name, args[i]);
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
                    frame.push_scope();
                    for (const auto& s : n.stmts) {
                        exec_stmt(*s, frame);
                        if (frame.returned) break;
                    }
                    frame.pop_scope();
                },
                [&](const VarDeclStmt& n) {
                    std::int64_t val = n.init ? eval_expr(*n.init, frame) : 0;
                    frame.declare(n.name, val);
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
                    frame.push_scope();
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
                    frame.pop_scope();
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

    std::int64_t eval_printf(const CallExpr& call, SourceLoc loc, Frame& frame) {
        const auto& fmt = std::get<StrLit>(call.args[0]->node).value;
        std::vector<std::int64_t> vals;
        vals.reserve(call.args.size() - 1);
        for (std::size_t i = 1; i < call.args.size(); ++i) {
            vals.push_back(eval_expr(*call.args[i], frame));
        }

        std::string rendered;
        std::size_t arg_idx = 0;

        for (std::size_t i = 0; i < fmt.size(); ++i) {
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
            while (i < fmt.size() && (fmt[i] == '-' || fmt[i] == '+' || fmt[i] == ' ' || fmt[i] == '0' || fmt[i] == '#')) {
                ++i;
            }
            while (i < fmt.size() && fmt[i] >= '0' && fmt[i] <= '9') {
                ++i;
            }
            bool is_long_long = false;
            bool is_long = false;
            if (i < fmt.size() && fmt[i] == 'l') {
                ++i;
                if (i < fmt.size() && fmt[i] == 'l') {
                    is_long_long = true;
                    ++i;
                } else {
                    is_long = true;
                }
            }

            if (i >= fmt.size()) {
                fail(loc, "incomplete format specifier in 'printf'");
            }
            if (arg_idx >= vals.size()) {
                fail(loc, "not enough arguments for 'printf' format string");
            }

            char conv = fmt[i];
            std::string spec = fmt.substr(start, i - start + 1);
            std::int64_t v = vals[arg_idx++];
            char buf[128];

            switch (conv) {
                case 'd':
                case 'i':
                    if (is_long_long) {
                        std::snprintf(buf, sizeof(buf), spec.c_str(), static_cast<long long>(v));
                    } else if (is_long) {
                        std::snprintf(buf, sizeof(buf), spec.c_str(), static_cast<long>(v));
                    } else {
                        std::snprintf(buf, sizeof(buf), spec.c_str(), static_cast<int>(v));
                    }
                    rendered += buf;
                    break;
                case 'u':
                case 'x':
                case 'X':
                case 'o':
                    if (is_long_long) {
                        std::snprintf(buf, sizeof(buf), spec.c_str(), static_cast<unsigned long long>(v));
                    } else if (is_long) {
                        std::snprintf(buf, sizeof(buf), spec.c_str(), static_cast<unsigned long>(v));
                    } else {
                        std::snprintf(buf, sizeof(buf), spec.c_str(), static_cast<unsigned int>(v));
                    }
                    rendered += buf;
                    break;
                case 'c':
                    rendered += static_cast<char>(v);
                    break;
                default:
                    fail(loc, std::string("unsupported format specifier '%") + conv + "'");
            }
        }

        out_ << rendered;
        out_.flush();
        return static_cast<std::int64_t>(rendered.size());
    }

    std::int64_t eval_expr(const Expr& expr, Frame& frame) {
        return std::visit(
            Overloaded{
                [&](const IntLit& n) -> std::int64_t {
                    return static_cast<std::int32_t>(n.value);
                },
                [&](const StrLit&) -> std::int64_t {
                    return 0;
                },
                [&](const VarExpr& n) -> std::int64_t {
                    auto* ptr = frame.lookup(n.name);
                    if (!ptr) {
                        fail(expr.loc, "undeclared variable '" + n.name + "'");
                    }
                    return *ptr;
                },
                [&](const AssignExpr& n) -> std::int64_t {
                    std::int64_t val = static_cast<std::int32_t>(eval_expr(*n.value, frame));
                    auto* ptr = frame.lookup(n.name);
                    if (!ptr) {
                        fail(expr.loc, "undeclared variable '" + n.name + "'");
                    }
                    *ptr = val;
                    return val;
                },
                [&](const UnaryExpr& n) -> std::int64_t {
                    std::int64_t v = eval_expr(*n.operand, frame);
                    switch (n.op) {
                        case UnaryOp::Neg: return static_cast<std::int32_t>(-v);
                        case UnaryOp::Not: return v == 0 ? 1 : 0;
                    }
                    return 0;
                },
                [&](const BinaryExpr& n) -> std::int64_t {
                    if (n.op == BinaryOp::And) {
                        if (eval_expr(*n.lhs, frame) == 0) return 0;
                        return eval_expr(*n.rhs, frame) != 0 ? 1 : 0;
                    }
                    if (n.op == BinaryOp::Or) {
                        if (eval_expr(*n.lhs, frame) != 0) return 1;
                        return eval_expr(*n.rhs, frame) != 0 ? 1 : 0;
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
                [&](const CallExpr& n) -> std::int64_t {
                    if (n.callee == "printf") {
                        return eval_printf(n, expr.loc, frame);
                    }
                    auto it = functions_.find(n.callee);
                    if (it == functions_.end()) {
                        fail(expr.loc, "unknown function '" + n.callee + "'");
                    }
                    std::vector<std::int64_t> args;
                    args.reserve(n.args.size());
                    for (const auto& arg : n.args) {
                        args.push_back(static_cast<std::int32_t>(eval_expr(*arg, frame)));
                    }
                    return static_cast<std::int32_t>(call_function(*it->second, args));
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
