#include "codegen.hpp"

#include <cstdint>
#include <ostream>
#include <string>
#include <unordered_map>
#include <vector>

namespace cc {

namespace {

template <class... Ts>
struct Overloaded : Ts... {
    using Ts::operator()...;
};

template <class... Ts>
Overloaded(Ts...) -> Overloaded<Ts...>;

std::size_t count_stmt_decls(const Stmt& stmt) {
    return std::visit(
        Overloaded{
            [](const BlockStmt& n) -> std::size_t {
                std::size_t total = 0;
                for (const auto& s : n.stmts) total += count_stmt_decls(*s);
                return total;
            },
            [](const VarDeclStmt&) -> std::size_t { return 1; },
            [](const IfStmt& n) -> std::size_t {
                std::size_t total = count_stmt_decls(*n.then_branch);
                if (n.else_branch) total += count_stmt_decls(*n.else_branch);
                return total;
            },
            [](const WhileStmt& n) -> std::size_t {
                return count_stmt_decls(*n.body);
            },
            [](const ForStmt& n) -> std::size_t {
                std::size_t total = count_stmt_decls(*n.body);
                if (n.init) total += count_stmt_decls(*n.init);
                return total;
            },
            [](const ReturnStmt&) -> std::size_t { return 0; },
            [](const ExprStmt&) -> std::size_t { return 0; },
        },
        stmt.node);
}

void write_asm_escaped(std::ostream& out, const std::string& s) {
    out << '"';
    for (unsigned char c : s) {
        switch (c) {
            case '\\': out << "\\\\"; break;
            case '"':  out << "\\\""; break;
            case '\n': out << "\\n"; break;
            case '\t': out << "\\t"; break;
            case '\r': out << "\\r"; break;
            default:
                if (c < 0x20 || c >= 0x7f) {
                    const char oct[] = "01234567";
                    out << '\\' << oct[(c >> 6) & 7] << oct[(c >> 3) & 7] << oct[c & 7];
                } else {
                    out << static_cast<char>(c);
                }
                break;
        }
    }
    out << '"';
}

class Arm64Generator {
public:
    explicit Arm64Generator(std::ostream& out) : out_(out) {}

    void generate(const Program& program) {
        out_ << "    .section __TEXT,__text,regular,pure_instructions\n";

        for (const auto& fn : program.functions) {
            emit_function(fn);
        }

        if (!string_pool_.empty()) {
            out_ << "\n    .section __TEXT,__cstring,cstring_literals\n";
            for (std::size_t i = 0; i < string_pool_.size(); ++i) {
                out_ << "L_.str." << i << ":\n    .asciz ";
                write_asm_escaped(out_, string_pool_[i]);
                out_ << "\n";
            }
        }

        out_ << "\n.subsections_via_symbols\n";
    }

private:
    std::ostream& out_;
    std::vector<std::string> string_pool_;
    std::vector<std::unordered_map<std::string, int>> scopes_;
    int next_local_offset_ = 0;
    int label_counter_ = 0;
    std::string ret_label_;

    std::string next_label(const char* prefix) {
        return std::string("L_") + prefix + "_" + std::to_string(label_counter_++);
    }

    int intern_string(const std::string& s) {
        int id = static_cast<int>(string_pool_.size());
        string_pool_.push_back(s);
        return id;
    }

    void push_scope() { scopes_.emplace_back(); }
    void pop_scope() { scopes_.pop_back(); }

    int alloc_local(const std::string& name) {
        next_local_offset_ += 4;
        int offset = next_local_offset_;
        scopes_.back()[name] = offset;
        return offset;
    }

    int lookup_local(const std::string& name) const {
        for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
            if (auto found = it->find(name); found != it->end()) {
                return found->second;
            }
        }
        return 0;
    }

    void emit_load_local(const char* reg_w, int offset) {
        if (offset <= 256) {
            out_ << "    ldur " << reg_w << ", [x29, #-" << offset << "]\n";
        } else {
            out_ << "    sub x9, x29, #" << offset << "\n";
            out_ << "    ldr " << reg_w << ", [x9]\n";
        }
    }

    void emit_store_local(const char* reg_w, int offset) {
        if (offset <= 256) {
            out_ << "    stur " << reg_w << ", [x29, #-" << offset << "]\n";
        } else {
            out_ << "    sub x9, x29, #" << offset << "\n";
            out_ << "    str " << reg_w << ", [x9]\n";
        }
    }

    void emit_mov_imm32(std::int32_t val) {
        if (val >= -65536 && val <= 65535) {
            out_ << "    mov w0, #" << val << "\n";
            return;
        }
        auto u = static_cast<std::uint32_t>(val);
        out_ << "    movz w0, #" << (u & 0xffffU) << "\n";
        out_ << "    movk w0, #" << ((u >> 16) & 0xffffU) << ", lsl #16\n";
    }

    void emit_function(const FunctionDecl& fn) {
        std::size_t total_vars = fn.params.size();
        for (const auto& stmt : fn.body) {
            total_vars += count_stmt_decls(*stmt);
        }
        std::size_t raw_bytes = total_vars * 4;
        std::size_t frame_bytes = ((raw_bytes + 15) / 16) * 16;

        scopes_.clear();
        next_local_offset_ = 0;
        ret_label_ = "L_ret_" + fn.name;

        out_ << "\n    .globl _" << fn.name << "\n";
        out_ << "    .p2align 2\n";
        out_ << "_" << fn.name << ":\n";
        out_ << "    stp x29, x30, [sp, #-16]!\n";
        out_ << "    mov x29, sp\n";
        if (frame_bytes > 0) {
            out_ << "    sub sp, sp, #" << frame_bytes << "\n";
        }

        push_scope();
        for (std::size_t i = 0; i < fn.params.size(); ++i) {
            int offset = alloc_local(fn.params[i].name);
            if (i < 8) {
                std::string reg = "w" + std::to_string(i);
                emit_store_local(reg.c_str(), offset);
            } else {
                std::size_t caller_off = 16 + (i - 8) * 8;
                out_ << "    ldr w9, [x29, #" << caller_off << "]\n";
                emit_store_local("w9", offset);
            }
        }

        for (const auto& stmt : fn.body) {
            emit_stmt(*stmt);
        }
        pop_scope();

        out_ << "    mov w0, #0\n";
        out_ << ret_label_ << ":\n";
        if (frame_bytes > 0) {
            out_ << "    mov sp, x29\n";
        }
        out_ << "    ldp x29, x30, [sp], #16\n";
        out_ << "    ret\n";
    }

    void emit_stmt(const Stmt& stmt) {
        std::visit(
            Overloaded{
                [&](const BlockStmt& n) {
                    push_scope();
                    for (const auto& s : n.stmts) {
                        emit_stmt(*s);
                    }
                    pop_scope();
                },
                [&](const VarDeclStmt& n) {
                    if (n.init) {
                        emit_expr(*n.init);
                    } else {
                        out_ << "    mov w0, #0\n";
                    }
                    int offset = alloc_local(n.name);
                    emit_store_local("w0", offset);
                },
                [&](const IfStmt& n) {
                    std::string else_lbl = next_label("else");
                    std::string end_lbl = next_label("endif");
                    emit_expr(*n.cond);
                    if (n.else_branch) {
                        out_ << "    cbz w0, " << else_lbl << "\n";
                        emit_stmt(*n.then_branch);
                        out_ << "    b " << end_lbl << "\n";
                        out_ << else_lbl << ":\n";
                        emit_stmt(*n.else_branch);
                        out_ << end_lbl << ":\n";
                    } else {
                        out_ << "    cbz w0, " << end_lbl << "\n";
                        emit_stmt(*n.then_branch);
                        out_ << end_lbl << ":\n";
                    }
                },
                [&](const WhileStmt& n) {
                    std::string cond_lbl = next_label("while_cond");
                    std::string end_lbl = next_label("while_end");
                    out_ << cond_lbl << ":\n";
                    emit_expr(*n.cond);
                    out_ << "    cbz w0, " << end_lbl << "\n";
                    emit_stmt(*n.body);
                    out_ << "    b " << cond_lbl << "\n";
                    out_ << end_lbl << ":\n";
                },
                [&](const ForStmt& n) {
                    push_scope();
                    if (n.init) {
                        emit_stmt(*n.init);
                    }
                    std::string cond_lbl = next_label("for_cond");
                    std::string end_lbl = next_label("for_end");
                    out_ << cond_lbl << ":\n";
                    if (n.cond) {
                        emit_expr(*n.cond);
                        out_ << "    cbz w0, " << end_lbl << "\n";
                    }
                    emit_stmt(*n.body);
                    if (n.step) {
                        emit_expr(*n.step);
                    }
                    out_ << "    b " << cond_lbl << "\n";
                    out_ << end_lbl << ":\n";
                    pop_scope();
                },
                [&](const ReturnStmt& n) {
                    if (n.value) {
                        emit_expr(*n.value);
                    } else {
                        out_ << "    mov w0, #0\n";
                    }
                    out_ << "    b " << ret_label_ << "\n";
                },
                [&](const ExprStmt& n) {
                    if (n.expr) {
                        emit_expr(*n.expr);
                    }
                },
            },
            stmt.node);
    }

    void emit_printf_call(const CallExpr& call) {
        const auto& fmt = std::get<StrLit>(call.args[0]->node).value;
        int str_id = intern_string(fmt);

        std::size_t var_count = call.args.size() - 1;
        std::size_t var_bytes = ((var_count * 8 + 15) / 16) * 16;

        if (var_bytes > 0) {
            out_ << "    sub sp, sp, #" << var_bytes << "\n";
            for (std::size_t i = 0; i < var_count; ++i) {
                emit_expr(*call.args[i + 1]);
                out_ << "    sxtw x0, w0\n";
                out_ << "    str x0, [sp, #" << (i * 8) << "]\n";
            }
        }

        out_ << "    adrp x0, L_.str." << str_id << "@PAGE\n";
        out_ << "    add x0, x0, L_.str." << str_id << "@PAGEOFF\n";
        out_ << "    bl _printf\n";

        if (var_bytes > 0) {
            out_ << "    add sp, sp, #" << var_bytes << "\n";
        }
    }

    void emit_expr(const Expr& expr) {
        std::visit(
            Overloaded{
                [&](const IntLit& n) {
                    emit_mov_imm32(static_cast<std::int32_t>(n.value));
                },
                [&](const StrLit&) {
                    out_ << "    mov w0, #0\n";
                },
                [&](const VarExpr& n) {
                    int offset = lookup_local(n.name);
                    emit_load_local("w0", offset);
                },
                [&](const AssignExpr& n) {
                    emit_expr(*n.value);
                    int offset = lookup_local(n.name);
                    emit_store_local("w0", offset);
                },
                [&](const UnaryExpr& n) {
                    emit_expr(*n.operand);
                    switch (n.op) {
                        case UnaryOp::Neg:
                            out_ << "    neg w0, w0\n";
                            break;
                        case UnaryOp::Not:
                            out_ << "    cmp w0, #0\n";
                            out_ << "    cset w0, eq\n";
                            break;
                    }
                },
                [&](const BinaryExpr& n) {
                    if (n.op == BinaryOp::And) {
                        std::string false_lbl = next_label("and_false");
                        std::string end_lbl = next_label("and_end");
                        emit_expr(*n.lhs);
                        out_ << "    cbz w0, " << false_lbl << "\n";
                        emit_expr(*n.rhs);
                        out_ << "    cmp w0, #0\n";
                        out_ << "    cset w0, ne\n";
                        out_ << "    b " << end_lbl << "\n";
                        out_ << false_lbl << ":\n";
                        out_ << "    mov w0, #0\n";
                        out_ << end_lbl << ":\n";
                        return;
                    }
                    if (n.op == BinaryOp::Or) {
                        std::string true_lbl = next_label("or_true");
                        std::string end_lbl = next_label("or_end");
                        emit_expr(*n.lhs);
                        out_ << "    cbnz w0, " << true_lbl << "\n";
                        emit_expr(*n.rhs);
                        out_ << "    cmp w0, #0\n";
                        out_ << "    cset w0, ne\n";
                        out_ << "    b " << end_lbl << "\n";
                        out_ << true_lbl << ":\n";
                        out_ << "    mov w0, #1\n";
                        out_ << end_lbl << ":\n";
                        return;
                    }

                    emit_expr(*n.lhs);
                    out_ << "    str w0, [sp, #-16]!\n";
                    emit_expr(*n.rhs);
                    out_ << "    ldr w1, [sp], #16\n";

                    switch (n.op) {
                        case BinaryOp::Add: out_ << "    add w0, w1, w0\n"; break;
                        case BinaryOp::Sub: out_ << "    sub w0, w1, w0\n"; break;
                        case BinaryOp::Mul: out_ << "    mul w0, w1, w0\n"; break;
                        case BinaryOp::Div: out_ << "    sdiv w0, w1, w0\n"; break;
                        case BinaryOp::Mod:
                            out_ << "    sdiv w2, w1, w0\n";
                            out_ << "    msub w0, w2, w0, w1\n";
                            break;
                        case BinaryOp::Eq:
                            out_ << "    cmp w1, w0\n";
                            out_ << "    cset w0, eq\n";
                            break;
                        case BinaryOp::Ne:
                            out_ << "    cmp w1, w0\n";
                            out_ << "    cset w0, ne\n";
                            break;
                        case BinaryOp::Lt:
                            out_ << "    cmp w1, w0\n";
                            out_ << "    cset w0, lt\n";
                            break;
                        case BinaryOp::Le:
                            out_ << "    cmp w1, w0\n";
                            out_ << "    cset w0, le\n";
                            break;
                        case BinaryOp::Gt:
                            out_ << "    cmp w1, w0\n";
                            out_ << "    cset w0, gt\n";
                            break;
                        case BinaryOp::Ge:
                            out_ << "    cmp w1, w0\n";
                            out_ << "    cset w0, ge\n";
                            break;
                        case BinaryOp::And:
                        case BinaryOp::Or:
                            break;
                    }
                },
                [&](const CallExpr& n) {
                    if (n.callee == "printf") {
                        emit_printf_call(n);
                        return;
                    }

                    std::size_t argc = n.args.size();
                    std::size_t reg_args = argc < 8 ? argc : 8;
                    std::size_t stack_args = argc > 8 ? (argc - 8) : 0;
                    std::size_t stack_bytes = ((stack_args * 8 + 15) / 16) * 16;

                    for (std::size_t i = 0; i < reg_args; ++i) {
                        emit_expr(*n.args[i]);
                        out_ << "    str w0, [sp, #-16]!\n";
                    }

                    if (stack_bytes > 0) {
                        out_ << "    sub sp, sp, #" << stack_bytes << "\n";
                        for (std::size_t i = 0; i < stack_args; ++i) {
                            emit_expr(*n.args[8 + i]);
                            out_ << "    sxtw x0, w0\n";
                            out_ << "    str x0, [sp, #" << (i * 8) << "]\n";
                        }
                    }

                    if (stack_bytes == 0) {
                        for (std::size_t i = reg_args; i > 0; --i) {
                            out_ << "    ldr w" << (i - 1) << ", [sp], #16\n";
                        }
                        out_ << "    bl _" << n.callee << "\n";
                    } else {
                        for (std::size_t i = 0; i < reg_args; ++i) {
                            std::size_t off = stack_bytes + (reg_args - 1 - i) * 16;
                            out_ << "    ldr w" << i << ", [sp, #" << off << "]\n";
                        }
                        out_ << "    bl _" << n.callee << "\n";
                        out_ << "    add sp, sp, #" << (stack_bytes + reg_args * 16) << "\n";
                    }
                },
            },
            expr.node);
    }
};

} // namespace

void emit_arm64_asm(const Program& program, std::ostream& out) {
    Arm64Generator gen(out);
    gen.generate(program);
}

} // namespace cc
