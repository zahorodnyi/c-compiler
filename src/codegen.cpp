#include "codegen.hpp"
#include "scope.hpp"

#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <ostream>
#include <string>
#include <string_view>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace cc {

namespace {

constexpr std::size_t align16(std::size_t bytes) {
    return (bytes + 15) & ~std::size_t{15};
}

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
                return count_stmt_decls(*n.then_branch) +
                       (n.else_branch ? count_stmt_decls(*n.else_branch) : 0);
            },
            [](const WhileStmt& n) -> std::size_t {
                return count_stmt_decls(*n.body);
            },
            [](const ForStmt& n) -> std::size_t {
                return count_stmt_decls(*n.body) + (n.init ? count_stmt_decls(*n.init) : 0);
            },
            [](const ReturnStmt&) -> std::size_t { return 0; },
            [](const ExprStmt&) -> std::size_t { return 0; },
        },
        stmt.node);
}

void write_asm_escaped(std::ostream& out, std::string_view s) {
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
                    out << std::format("\\{:03o}", static_cast<unsigned>(c));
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
    ScopeStack<int> scopes_;
    int next_local_offset_ = 0;
    int label_counter_ = 0;
    std::string ret_label_;

    std::string next_label(std::string_view prefix) {
        return std::format("L_{}_{}", prefix, label_counter_++);
    }

    int alloc_local(const std::string& name) {
        next_local_offset_ += 4;
        scopes_.declare(name, next_local_offset_);
        return next_local_offset_;
    }

    int lookup_local(const std::string& name) const {
        return *scopes_.lookup(name);
    }

    void emit_load_local(std::string_view reg_w, int offset) {
        if (offset <= 256) {
            out_ << "    ldur " << reg_w << ", [x29, #-" << offset << "]\n";
        } else {
            out_ << "    sub x9, x29, #" << offset << "\n";
            out_ << "    ldr " << reg_w << ", [x9]\n";
        }
    }

    void emit_store_local(std::string_view reg_w, int offset) {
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
        std::size_t frame_bytes = align16(total_vars * 4);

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

        scopes_.push();
        for (std::size_t i = 0; i < fn.params.size(); ++i) {
            int offset = alloc_local(fn.params[i].name);
            if (i < 8) {
                emit_store_local(std::format("w{}", i), offset);
            } else {
                out_ << "    ldr w9, [x29, #" << (16 + (i - 8) * 8) << "]\n";
                emit_store_local("w9", offset);
            }
        }

        for (const auto& stmt : fn.body) {
            emit_stmt(*stmt);
        }
        scopes_.pop();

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
                    scopes_.push();
                    for (const auto& s : n.stmts) emit_stmt(*s);
                    scopes_.pop();
                },
                [&](const VarDeclStmt& n) {
                    if (n.init) {
                        emit_expr(*n.init);
                    } else {
                        out_ << "    mov w0, #0\n";
                    }
                    emit_store_local("w0", alloc_local(n.name));
                },
                [&](const IfStmt& n) {
                    std::string end_lbl = next_label("endif");
                    emit_expr(*n.cond);
                    if (n.else_branch) {
                        std::string else_lbl = next_label("else");
                        out_ << "    cbz w0, " << else_lbl << "\n";
                        emit_stmt(*n.then_branch);
                        out_ << "    b " << end_lbl << "\n";
                        out_ << else_lbl << ":\n";
                        emit_stmt(*n.else_branch);
                    } else {
                        out_ << "    cbz w0, " << end_lbl << "\n";
                        emit_stmt(*n.then_branch);
                    }
                    out_ << end_lbl << ":\n";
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
                    scopes_.push();
                    if (n.init) emit_stmt(*n.init);
                    std::string cond_lbl = next_label("for_cond");
                    std::string end_lbl = next_label("for_end");
                    out_ << cond_lbl << ":\n";
                    if (n.cond) {
                        emit_expr(*n.cond);
                        out_ << "    cbz w0, " << end_lbl << "\n";
                    }
                    emit_stmt(*n.body);
                    if (n.step) emit_expr(*n.step);
                    out_ << "    b " << cond_lbl << "\n";
                    out_ << end_lbl << ":\n";
                    scopes_.pop();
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
                    if (n.expr) emit_expr(*n.expr);
                },
            },
            stmt.node);
    }

    void emit_printf_call(const CallExpr& call) {
        std::size_t str_id = string_pool_.size();
        string_pool_.push_back(std::get<StrLit>(call.args[0]->node).value);

        std::size_t var_count = call.args.size() - 1;
        std::size_t var_bytes = align16(var_count * 8);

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
                    emit_load_local("w0", lookup_local(n.name));
                },
                [&](const AssignExpr& n) {
                    emit_expr(*n.value);
                    emit_store_local("w0", lookup_local(n.name));
                },
                [&](const IncDecExpr& n) {
                    int offset = lookup_local(n.name);
                    emit_load_local("w0", offset);
                    out_ << (n.is_inc ? "    add w1, w0, #1\n" : "    sub w1, w0, #1\n");
                    emit_store_local("w1", offset);
                    if (!n.is_postfix) {
                        out_ << "    mov w0, w1\n";
                    }
                },
                [&](const UnaryExpr& n) {
                    emit_expr(*n.operand);
                    switch (n.op) {
                        case UnaryOp::Neg: out_ << "    neg w0, w0\n"; break;
                        case UnaryOp::Not: out_ << "    cmp w0, #0\n    cset w0, eq\n"; break;
                    }
                },
                [&](const BinaryExpr& n) {
                    if (n.op == BinaryOp::And || n.op == BinaryOp::Or) {
                        bool is_and = (n.op == BinaryOp::And);
                        std::string short_lbl = next_label(is_and ? "and_false" : "or_true");
                        std::string end_lbl = next_label(is_and ? "and_end" : "or_end");
                        emit_expr(*n.lhs);
                        out_ << (is_and ? "    cbz w0, " : "    cbnz w0, ") << short_lbl << "\n";
                        emit_expr(*n.rhs);
                        out_ << "    cmp w0, #0\n    cset w0, ne\n    b " << end_lbl << "\n";
                        out_ << short_lbl << ":\n    mov w0, #" << (is_and ? 0 : 1) << "\n";
                        out_ << end_lbl << ":\n";
                        return;
                    }

                    emit_expr(*n.lhs);
                    out_ << "    str w0, [sp, #-16]!\n";
                    emit_expr(*n.rhs);
                    out_ << "    ldr w1, [sp], #16\n";

                    auto emit_cmp = [&](std::string_view cond) {
                        out_ << "    cmp w1, w0\n    cset w0, " << cond << "\n";
                    };

                    switch (n.op) {
                        case BinaryOp::Add: out_ << "    add w0, w1, w0\n"; break;
                        case BinaryOp::Sub: out_ << "    sub w0, w1, w0\n"; break;
                        case BinaryOp::Mul: out_ << "    mul w0, w1, w0\n"; break;
                        case BinaryOp::Div: out_ << "    sdiv w0, w1, w0\n"; break;
                        case BinaryOp::Mod:
                            out_ << "    sdiv w2, w1, w0\n    msub w0, w2, w0, w1\n";
                            break;
                        case BinaryOp::Eq: emit_cmp("eq"); break;
                        case BinaryOp::Ne: emit_cmp("ne"); break;
                        case BinaryOp::Lt: emit_cmp("lt"); break;
                        case BinaryOp::Le: emit_cmp("le"); break;
                        case BinaryOp::Gt: emit_cmp("gt"); break;
                        case BinaryOp::Ge: emit_cmp("ge"); break;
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
                    std::size_t stack_bytes = align16(stack_args * 8);

                    if (stack_bytes > 0) {
                        out_ << "    sub sp, sp, #" << stack_bytes << "\n";
                        for (std::size_t i = 0; i < stack_args; ++i) {
                            emit_expr(*n.args[8 + i]);
                            out_ << "    sxtw x0, w0\n";
                            out_ << "    str x0, [sp, #" << (i * 8) << "]\n";
                        }
                    }

                    for (std::size_t i = 0; i < reg_args; ++i) {
                        emit_expr(*n.args[i]);
                        out_ << "    str w0, [sp, #-16]!\n";
                    }
                    for (std::size_t i = reg_args; i > 0; --i) {
                        out_ << "    ldr w" << (i - 1) << ", [sp], #16\n";
                    }

                    out_ << "    bl _" << n.callee << "\n";

                    if (stack_bytes > 0) {
                        out_ << "    add sp, sp, #" << stack_bytes << "\n";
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

std::expected<void, std::string> compile_executable(
    const Program& program,
    const std::string& output_path) {
    auto tmp_asm = std::filesystem::temp_directory_path() /
                   std::format("c_compiler_{}.s", getpid());
    {
        std::ofstream asm_out(tmp_asm);
        if (!asm_out) {
            return std::unexpected("error: cannot create temporary assembly file");
        }
        emit_arm64_asm(program, asm_out);
    }

    std::string asm_path = tmp_asm.string();
    pid_t pid = fork();
    if (pid == 0) {
        const char* argv[] = {"clang", asm_path.c_str(), "-o", output_path.c_str(), nullptr};
        execvp("clang", const_cast<char* const*>(argv));
        _exit(127);
    }

    int status = 0;
    bool ok = (pid > 0) && (waitpid(pid, &status, 0) > 0) &&
              WIFEXITED(status) && (WEXITSTATUS(status) == 0);

    std::error_code ec;
    std::filesystem::remove(tmp_asm, ec);

    if (!ok) {
        return std::unexpected("error: assembler/linker failed");
    }
    return {};
}

} // namespace cc
