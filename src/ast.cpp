#include "ast.hpp"

#include <ostream>
#include <sstream>

namespace cc {

namespace {

template <class... Ts>
struct Overloaded : Ts... {
    using Ts::operator()...;
};

template <class... Ts>
Overloaded(Ts...) -> Overloaded<Ts...>;

void indent_to(std::ostream& out, int depth) {
    for (int i = 0; i < depth; ++i) {
        out << "  ";
    }
}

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
                    const char hex[] = "0123456789abcdef";
                    out << "\\u00" << hex[(c >> 4) & 0xf] << hex[c & 0xf];
                } else {
                    out << static_cast<char>(c);
                }
                break;
        }
    }
    out << '"';
}

void dump_expr_text(const Expr& expr, std::ostream& out, int depth) {
    indent_to(out, depth);
    std::visit(
        Overloaded{
            [&](const IntLit& n) {
                out << "IntLit " << n.value << "\n";
            },
            [&](const StrLit& n) {
                out << "StrLit \"" << escape_text(n.value) << "\"\n";
            },
            [&](const VarExpr& n) {
                out << "VarExpr " << n.name << "\n";
            },
            [&](const AssignExpr& n) {
                out << "AssignExpr " << n.name << " =\n";
                dump_expr_text(*n.value, out, depth + 1);
            },
            [&](const UnaryExpr& n) {
                out << "UnaryExpr " << unary_op_str(n.op) << "\n";
                dump_expr_text(*n.operand, out, depth + 1);
            },
            [&](const BinaryExpr& n) {
                out << "BinaryExpr " << binary_op_str(n.op) << "\n";
                dump_expr_text(*n.lhs, out, depth + 1);
                dump_expr_text(*n.rhs, out, depth + 1);
            },
            [&](const CallExpr& n) {
                out << "CallExpr " << n.callee << "\n";
                for (const auto& arg : n.args) {
                    dump_expr_text(*arg, out, depth + 1);
                }
            },
        },
        expr.node);
}

void dump_stmt_text(const Stmt& stmt, std::ostream& out, int depth) {
    indent_to(out, depth);
    std::visit(
        Overloaded{
            [&](const BlockStmt& n) {
                out << "BlockStmt\n";
                for (const auto& s : n.stmts) {
                    dump_stmt_text(*s, out, depth + 1);
                }
            },
            [&](const VarDeclStmt& n) {
                out << "VarDeclStmt " << type_name(n.type) << " " << n.name << "\n";
                if (n.init) {
                    dump_expr_text(*n.init, out, depth + 1);
                }
            },
            [&](const IfStmt& n) {
                out << "IfStmt\n";
                dump_expr_text(*n.cond, out, depth + 1);
                dump_stmt_text(*n.then_branch, out, depth + 1);
                if (n.else_branch) {
                    dump_stmt_text(*n.else_branch, out, depth + 1);
                }
            },
            [&](const WhileStmt& n) {
                out << "WhileStmt\n";
                dump_expr_text(*n.cond, out, depth + 1);
                dump_stmt_text(*n.body, out, depth + 1);
            },
            [&](const ForStmt& n) {
                out << "ForStmt\n";
                if (n.init) dump_stmt_text(*n.init, out, depth + 1);
                if (n.cond) dump_expr_text(*n.cond, out, depth + 1);
                if (n.step) dump_expr_text(*n.step, out, depth + 1);
                dump_stmt_text(*n.body, out, depth + 1);
            },
            [&](const ReturnStmt& n) {
                out << "ReturnStmt\n";
                if (n.value) {
                    dump_expr_text(*n.value, out, depth + 1);
                }
            },
            [&](const ExprStmt& n) {
                out << "ExprStmt\n";
                if (n.expr) {
                    dump_expr_text(*n.expr, out, depth + 1);
                }
            },
        },
        stmt.node);
}

struct JsonNode {
    std::string kind;
    std::string label;
    SourceLoc loc;
    std::vector<JsonNode> children;
};

JsonNode build_expr_json(const Expr& expr) {
    return std::visit(
        Overloaded{
            [&](const IntLit& n) -> JsonNode {
                return {"IntLit", std::to_string(n.value), expr.loc, {}};
            },
            [&](const StrLit& n) -> JsonNode {
                return {"StrLit", "\"" + escape_text(n.value) + "\"", expr.loc, {}};
            },
            [&](const VarExpr& n) -> JsonNode {
                return {"VarExpr", n.name, expr.loc, {}};
            },
            [&](const AssignExpr& n) -> JsonNode {
                return {"AssignExpr", n.name + " =", expr.loc, {build_expr_json(*n.value)}};
            },
            [&](const UnaryExpr& n) -> JsonNode {
                return {"UnaryExpr", std::string(unary_op_str(n.op)), expr.loc, {build_expr_json(*n.operand)}};
            },
            [&](const BinaryExpr& n) -> JsonNode {
                return {
                    "BinaryExpr",
                    std::string(binary_op_str(n.op)),
                    expr.loc,
                    {build_expr_json(*n.lhs), build_expr_json(*n.rhs)},
                };
            },
            [&](const CallExpr& n) -> JsonNode {
                std::vector<JsonNode> kids;
                kids.reserve(n.args.size());
                for (const auto& arg : n.args) {
                    kids.push_back(build_expr_json(*arg));
                }
                return {"CallExpr", n.callee + "()", expr.loc, std::move(kids)};
            },
        },
        expr.node);
}

JsonNode build_stmt_json(const Stmt& stmt) {
    return std::visit(
        Overloaded{
            [&](const BlockStmt& n) -> JsonNode {
                std::vector<JsonNode> kids;
                kids.reserve(n.stmts.size());
                for (const auto& s : n.stmts) {
                    kids.push_back(build_stmt_json(*s));
                }
                return {"BlockStmt", "{...}", stmt.loc, std::move(kids)};
            },
            [&](const VarDeclStmt& n) -> JsonNode {
                std::vector<JsonNode> kids;
                if (n.init) {
                    kids.push_back(build_expr_json(*n.init));
                }
                std::string label = std::string(type_name(n.type)) + " " + n.name;
                return {"VarDeclStmt", std::move(label), stmt.loc, std::move(kids)};
            },
            [&](const IfStmt& n) -> JsonNode {
                std::vector<JsonNode> kids;
                kids.push_back(build_expr_json(*n.cond));
                kids.push_back(build_stmt_json(*n.then_branch));
                if (n.else_branch) {
                    kids.push_back(build_stmt_json(*n.else_branch));
                }
                return {"IfStmt", n.else_branch ? "if / else" : "if", stmt.loc, std::move(kids)};
            },
            [&](const WhileStmt& n) -> JsonNode {
                return {
                    "WhileStmt",
                    "while",
                    stmt.loc,
                    {build_expr_json(*n.cond), build_stmt_json(*n.body)},
                };
            },
            [&](const ForStmt& n) -> JsonNode {
                std::vector<JsonNode> kids;
                if (n.init) kids.push_back(build_stmt_json(*n.init));
                if (n.cond) kids.push_back(build_expr_json(*n.cond));
                if (n.step) kids.push_back(build_expr_json(*n.step));
                kids.push_back(build_stmt_json(*n.body));
                return {"ForStmt", "for", stmt.loc, std::move(kids)};
            },
            [&](const ReturnStmt& n) -> JsonNode {
                std::vector<JsonNode> kids;
                if (n.value) {
                    kids.push_back(build_expr_json(*n.value));
                }
                return {"ReturnStmt", "return", stmt.loc, std::move(kids)};
            },
            [&](const ExprStmt& n) -> JsonNode {
                std::vector<JsonNode> kids;
                if (n.expr) {
                    kids.push_back(build_expr_json(*n.expr));
                }
                return {"ExprStmt", "expr", stmt.loc, std::move(kids)};
            },
        },
        stmt.node);
}

void write_json_node(const JsonNode& node, std::ostream& out, int depth) {
    indent_to(out, depth);
    out << "{\n";
    indent_to(out, depth + 1);
    out << "\"kind\": ";
    write_json_str(out, node.kind);
    out << ",\n";
    indent_to(out, depth + 1);
    out << "\"label\": ";
    write_json_str(out, node.label);
    out << ",\n";
    indent_to(out, depth + 1);
    out << "\"line\": " << node.loc.line << ",\n";
    indent_to(out, depth + 1);
    out << "\"col\": " << node.loc.col;
    if (!node.children.empty()) {
        out << ",\n";
        indent_to(out, depth + 1);
        out << "\"children\": [\n";
        for (std::size_t i = 0; i < node.children.size(); ++i) {
            write_json_node(node.children[i], out, depth + 2);
            if (i + 1 < node.children.size()) {
                out << ",";
            }
            out << "\n";
        }
        indent_to(out, depth + 1);
        out << "]";
    }
    out << "\n";
    indent_to(out, depth);
    out << "}";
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
    out << "Program\n";
    for (const auto& fn : program.functions) {
        indent_to(out, 1);
        out << "FunctionDecl " << type_name(fn.return_type) << " " << fn.name << "(";
        for (std::size_t i = 0; i < fn.params.size(); ++i) {
            if (i > 0) out << ", ";
            out << type_name(fn.params[i].type) << " " << fn.params[i].name;
        }
        out << ")\n";
        for (const auto& stmt : fn.body) {
            dump_stmt_text(*stmt, out, 2);
        }
    }
}

void dump_ast_json(const Program& program, std::ostream& out) {
    JsonNode root{"Program", "TranslationUnit", {1, 1}, {}};
    root.children.reserve(program.functions.size());

    for (const auto& fn : program.functions) {
        std::ostringstream sig;
        sig << type_name(fn.return_type) << " " << fn.name << "(";
        for (std::size_t i = 0; i < fn.params.size(); ++i) {
            if (i > 0) sig << ", ";
            sig << type_name(fn.params[i].type) << " " << fn.params[i].name;
        }
        sig << ")";

        JsonNode fn_node{"FunctionDecl", sig.str(), fn.loc, {}};
        for (const auto& param : fn.params) {
            fn_node.children.push_back({
                "Param",
                std::string(type_name(param.type)) + " " + param.name,
                param.loc,
                {},
            });
        }
        for (const auto& stmt : fn.body) {
            fn_node.children.push_back(build_stmt_json(*stmt));
        }
        root.children.push_back(std::move(fn_node));
    }

    write_json_node(root, out, 0);
    out << "\n";
}

} // namespace cc
