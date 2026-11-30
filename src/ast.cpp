#include "ast.hpp"

#include <format>
#include <ostream>

namespace cc {

namespace {

struct DumpNode {
    std::string_view kind;
    std::string text_label;
    std::string json_label;
    SourceLoc loc;
    std::vector<DumpNode> children;
};

std::string escape_text(std::string_view s) {
    std::string res;
    res.reserve(s.size());
    for (char c : s) {
        switch (c) {
            case '\n': res += "\\n"; break;
            case '\t': res += "\\t"; break;
            case '\r': res += "\\r"; break;
            case '\\': res += "\\\\"; break;
            case '"':  res += "\\\""; break;
            default:   res += c; break;
        }
    }
    return res;
}

void write_json_str(std::ostream& out, std::string_view s) {
    out << '"';
    for (unsigned char c : s) {
        switch (c) {
            case '"':  out << "\\\""; break;
            case '\\': out << "\\\\"; break;
            case '\b': out << "\\b"; break;
            case '\f': out << "\\f"; break;
            case '\n': out << "\\n"; break;
            case '\r': out << "\\r"; break;
            case '\t': out << "\\t"; break;
            default:
                if (c < 0x20) {
                    out << std::format("\\u{:04x}", static_cast<unsigned>(c));
                } else {
                    out << static_cast<char>(c);
                }
                break;
        }
    }
    out << '"';
}

std::string format_inc_dec(const IncDecExpr& n) {
    std::string_view op = n.is_inc ? "++" : "--";
    return n.is_postfix ? std::format("{}{}", n.name, op)
                        : std::format("{}{}", op, n.name);
}

std::string format_signature(const FunctionDecl& fn) {
    std::string sig = std::format("{} {}(", type_name(fn.return_type), fn.name);
    for (std::size_t i = 0; i < fn.params.size(); ++i) {
        if (i > 0) sig += ", ";
        sig += std::format("{} {}", type_name(fn.params[i].type), fn.params[i].name);
    }
    sig += ')';
    return sig;
}

DumpNode build_expr_node(const Expr& expr) {
    return std::visit(
        Overloaded{
            [&](const IntLit& n) -> DumpNode {
                std::string s = std::to_string(n.value);
                return {"IntLit", s, s, expr.loc, {}};
            },
            [&](const StrLit& n) -> DumpNode {
                std::string s = "\"" + escape_text(n.value) + "\"";
                return {"StrLit", s, s, expr.loc, {}};
            },
            [&](const VarExpr& n) -> DumpNode {
                return {"VarExpr", n.name, n.name, expr.loc, {}};
            },
            [&](const AssignExpr& n) -> DumpNode {
                std::string s = n.name + " =";
                return {"AssignExpr", s, s, expr.loc, {build_expr_node(*n.value)}};
            },
            [&](const IncDecExpr& n) -> DumpNode {
                std::string s = format_inc_dec(n);
                return {"UnaryExpr", s, s, expr.loc, {}};
            },
            [&](const UnaryExpr& n) -> DumpNode {
                std::string s(unary_op_str(n.op));
                return {"UnaryExpr", s, s, expr.loc, {build_expr_node(*n.operand)}};
            },
            [&](const BinaryExpr& n) -> DumpNode {
                std::string s(binary_op_str(n.op));
                return {"BinaryExpr", s, s, expr.loc, {build_expr_node(*n.lhs), build_expr_node(*n.rhs)}};
            },
            [&](const CallExpr& n) -> DumpNode {
                std::vector<DumpNode> kids;
                kids.reserve(n.args.size());
                for (const auto& arg : n.args) {
                    kids.push_back(build_expr_node(*arg));
                }
                return {"CallExpr", n.callee, n.callee + "()", expr.loc, std::move(kids)};
            },
        },
        expr.node);
}

DumpNode build_stmt_node(const Stmt& stmt) {
    return std::visit(
        Overloaded{
            [&](const BlockStmt& n) -> DumpNode {
                std::vector<DumpNode> kids;
                kids.reserve(n.stmts.size());
                for (const auto& s : n.stmts) {
                    kids.push_back(build_stmt_node(*s));
                }
                return {"BlockStmt", "", "{...}", stmt.loc, std::move(kids)};
            },
            [&](const VarDeclStmt& n) -> DumpNode {
                std::vector<DumpNode> kids;
                if (n.init) kids.push_back(build_expr_node(*n.init));
                std::string s = std::format("{} {}", type_name(n.type), n.name);
                return {"VarDeclStmt", s, s, stmt.loc, std::move(kids)};
            },
            [&](const IfStmt& n) -> DumpNode {
                std::vector<DumpNode> kids;
                kids.push_back(build_expr_node(*n.cond));
                kids.push_back(build_stmt_node(*n.then_branch));
                if (n.else_branch) kids.push_back(build_stmt_node(*n.else_branch));
                return {"IfStmt", "", n.else_branch ? "if / else" : "if", stmt.loc, std::move(kids)};
            },
            [&](const WhileStmt& n) -> DumpNode {
                return {"WhileStmt", "", "while", stmt.loc, {build_expr_node(*n.cond), build_stmt_node(*n.body)}};
            },
            [&](const ForStmt& n) -> DumpNode {
                std::vector<DumpNode> kids;
                if (n.init) kids.push_back(build_stmt_node(*n.init));
                if (n.cond) kids.push_back(build_expr_node(*n.cond));
                if (n.step) kids.push_back(build_expr_node(*n.step));
                kids.push_back(build_stmt_node(*n.body));
                return {"ForStmt", "", "for", stmt.loc, std::move(kids)};
            },
            [&](const ReturnStmt& n) -> DumpNode {
                std::vector<DumpNode> kids;
                if (n.value) kids.push_back(build_expr_node(*n.value));
                return {"ReturnStmt", "", "return", stmt.loc, std::move(kids)};
            },
            [&](const ExprStmt& n) -> DumpNode {
                std::vector<DumpNode> kids;
                if (n.expr) kids.push_back(build_expr_node(*n.expr));
                return {"ExprStmt", "", "expr", stmt.loc, std::move(kids)};
            },
        },
        stmt.node);
}

DumpNode build_program_node(const Program& program) {
    DumpNode root{"Program", "", "TranslationUnit", {1, 1}, {}};
    root.children.reserve(program.functions.size());

    for (const auto& fn : program.functions) {
        std::string sig = format_signature(fn);
        DumpNode fn_node{"FunctionDecl", sig, sig, fn.loc, {}};
        for (const auto& param : fn.params) {
            std::string p = std::format("{} {}", type_name(param.type), param.name);
            fn_node.children.push_back({"Param", p, p, param.loc, {}});
        }
        for (const auto& stmt : fn.body) {
            fn_node.children.push_back(build_stmt_node(*stmt));
        }
        root.children.push_back(std::move(fn_node));
    }
    return root;
}

void write_text_node(const DumpNode& node, std::ostream& out, int depth) {
    if (node.kind == "Param") {
        return;
    }
    out << std::string(static_cast<std::size_t>(depth * 2), ' ') << node.kind;
    if (!node.text_label.empty()) {
        out << ' ' << node.text_label;
    }
    out << '\n';
    for (const auto& child : node.children) {
        write_text_node(child, out, depth + 1);
    }
}

void write_json_node(const DumpNode& node, std::ostream& out, int depth) {
    std::string pad(static_cast<std::size_t>(depth * 2), ' ');
    std::string inner(static_cast<std::size_t>((depth + 1) * 2), ' ');

    out << pad << "{\n"
        << inner << "\"kind\": ";
    write_json_str(out, node.kind);
    out << ",\n"
        << inner << "\"label\": ";
    write_json_str(out, node.json_label);
    out << ",\n"
        << inner << "\"line\": " << node.loc.line << ",\n"
        << inner << "\"col\": " << node.loc.col;

    if (!node.children.empty()) {
        out << ",\n" << inner << "\"children\": [\n";
        for (std::size_t i = 0; i < node.children.size(); ++i) {
            write_json_node(node.children[i], out, depth + 2);
            if (i + 1 < node.children.size()) {
                out << ',';
            }
            out << '\n';
        }
        out << inner << ']';
    }

    out << '\n' << pad << '}';
}

} // namespace

std::string_view type_name(Type type) {
    switch (type) {
        case Type::Int:  return "int";
        case Type::Void: return "void";
    }
    return "unknown";
}

std::string_view unary_op_str(UnaryOp op) {
    switch (op) {
        case UnaryOp::Neg: return "-";
        case UnaryOp::Not: return "!";
    }
    return "?";
}

std::string_view binary_op_str(BinaryOp op) {
    switch (op) {
        case BinaryOp::Add: return "+";
        case BinaryOp::Sub: return "-";
        case BinaryOp::Mul: return "*";
        case BinaryOp::Div: return "/";
        case BinaryOp::Mod: return "%";
        case BinaryOp::Eq:  return "==";
        case BinaryOp::Ne:  return "!=";
        case BinaryOp::Lt:  return "<";
        case BinaryOp::Le:  return "<=";
        case BinaryOp::Gt:  return ">";
        case BinaryOp::Ge:  return ">=";
        case BinaryOp::And: return "&&";
        case BinaryOp::Or:  return "||";
    }
    return "?";
}

void dump_ast_text(const Program& program, std::ostream& out) {
    write_text_node(build_program_node(program), out, 0);
}

void dump_ast_json(const Program& program, std::ostream& out) {
    write_json_node(build_program_node(program), out, 0);
    out << '\n';
}

} // namespace cc
