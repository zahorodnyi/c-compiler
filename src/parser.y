%{
#include "ast.hpp"
#include "parser.hpp"

#include <cstdio>
#include <format>
#include <memory>
#include <string>
#include <utility>
#include <vector>

extern FILE* yyin;
extern int yylex();
extern int yylex_destroy();
extern void lexer_reset();

namespace {

cc::Program* g_parsed_program = nullptr;
std::string g_parse_error;
std::string g_current_file;

cc::Expr* make_expr(int line, int col, cc::Expr::Node node) {
    return new cc::Expr{cc::SourceLoc{line, col}, std::move(node)};
}

cc::Stmt* make_stmt(int line, int col, cc::Stmt::Node node) {
    return new cc::Stmt{cc::SourceLoc{line, col}, std::move(node)};
}

cc::Expr* make_bin(int line, int col, cc::BinaryOp op, cc::Expr* lhs, cc::Expr* rhs) {
    return make_expr(line, col, cc::BinaryExpr{op, cc::ExprPtr(lhs), cc::ExprPtr(rhs)});
}

cc::Expr* make_compound_assign(
    cc::SourceLoc id_loc,
    cc::SourceLoc op_loc,
    std::string name,
    cc::BinaryOp op,
    cc::Expr* rhs) {
    auto lhs = cc::ExprPtr(make_expr(id_loc.line, id_loc.col, cc::VarExpr{name}));
    auto bin = cc::ExprPtr(make_bin(op_loc.line, op_loc.col, op, lhs.release(), rhs));
    return make_expr(op_loc.line, op_loc.col, cc::AssignExpr{std::move(name), std::move(bin)});
}

} // namespace

void yyerror(const char* msg);
%}

%locations
%error-verbose

%union {
    long long int_val;
    std::string* str_val;
    cc::Type type_val;
    cc::Expr* expr;
    cc::Stmt* stmt;
    std::vector<cc::ExprPtr>* expr_list;
    std::vector<cc::StmtPtr>* stmt_list;
    std::vector<cc::Param>* param_list;
}

%token <int_val> TOK_INT_LIT "integer literal"
%token <str_val> TOK_STR_LIT "string literal"
%token <str_val> TOK_IDENT   "identifier"

%token TOK_INT    "int"
%token TOK_VOID   "void"
%token TOK_IF     "if"
%token TOK_ELSE   "else"
%token TOK_WHILE  "while"
%token TOK_FOR    "for"
%token TOK_RETURN "return"

%token TOK_EQ           "=="
%token TOK_NE           "!="
%token TOK_LE           "<="
%token TOK_GE           ">="
%token TOK_AND          "&&"
%token TOK_OR           "||"
%token TOK_PLUS_ASSIGN  "+="
%token TOK_MINUS_ASSIGN "-="
%token TOK_INC          "++"
%token TOK_DEC          "--"

%nonassoc LOWER_THAN_ELSE
%nonassoc TOK_ELSE

%left TOK_OR
%left TOK_AND
%left TOK_EQ TOK_NE
%left '<' TOK_LE '>' TOK_GE
%left '+' '-'
%left '*' '/' '%'
%right '!' UMINUS

%type <type_val>   type_spec
%type <param_list> param_list param_list_opt
%type <stmt_list>  stmt_list block_body
%type <stmt>       stmt block_stmt var_decl_stmt if_stmt while_stmt for_stmt for_init return_stmt expr_stmt
%type <expr>       expr expr_opt rvalue primary_expr
%type <expr_list>  arg_list arg_list_opt

%start translation_unit

%%

translation_unit
    : /* empty */
    | translation_unit function_decl
    ;

type_spec
    : TOK_INT  { $$ = cc::Type::Int; }
    | TOK_VOID { $$ = cc::Type::Void; }
    ;

function_decl
    : type_spec TOK_IDENT '(' param_list_opt ')' '{' block_body '}'
        {
            g_parsed_program->functions.push_back(cc::FunctionDecl{
                $1,
                std::move(*$2),
                std::move(*$4),
                std::move(*$7),
                cc::SourceLoc{@2.first_line, @2.first_column}
            });
            delete $2;
            delete $4;
            delete $7;
        }
    ;

param_list_opt
    : /* empty */ { $$ = new std::vector<cc::Param>(); }
    | TOK_VOID    { $$ = new std::vector<cc::Param>(); }
    | param_list  { $$ = $1; }
    ;

param_list
    : type_spec TOK_IDENT
        {
            $$ = new std::vector<cc::Param>();
            $$->push_back(cc::Param{$1, std::move(*$2), cc::SourceLoc{@2.first_line, @2.first_column}});
            delete $2;
        }
    | param_list ',' type_spec TOK_IDENT
        {
            $1->push_back(cc::Param{$3, std::move(*$4), cc::SourceLoc{@4.first_line, @4.first_column}});
            delete $4;
            $$ = $1;
        }
    ;

block_body
    : /* empty */ { $$ = new std::vector<cc::StmtPtr>(); }
    | stmt_list   { $$ = $1; }
    ;

stmt_list
    : stmt
        {
            $$ = new std::vector<cc::StmtPtr>();
            $$->push_back(cc::StmtPtr($1));
        }
    | stmt_list stmt
        {
            $1->push_back(cc::StmtPtr($2));
            $$ = $1;
        }
    ;

stmt
    : block_stmt    { $$ = $1; }
    | var_decl_stmt { $$ = $1; }
    | if_stmt       { $$ = $1; }
    | while_stmt    { $$ = $1; }
    | for_stmt      { $$ = $1; }
    | return_stmt   { $$ = $1; }
    | expr_stmt     { $$ = $1; }
    ;

block_stmt
    : '{' block_body '}'
        {
            $$ = make_stmt(@1.first_line, @1.first_column, cc::BlockStmt{std::move(*$2)});
            delete $2;
        }
    ;

var_decl_stmt
    : type_spec TOK_IDENT ';'
        {
            $$ = make_stmt(@1.first_line, @1.first_column, cc::VarDeclStmt{$1, std::move(*$2), nullptr});
            delete $2;
        }
    | type_spec TOK_IDENT '=' expr ';'
        {
            $$ = make_stmt(@1.first_line, @1.first_column, cc::VarDeclStmt{$1, std::move(*$2), cc::ExprPtr($4)});
            delete $2;
        }
    ;

if_stmt
    : TOK_IF '(' expr ')' stmt %prec LOWER_THAN_ELSE
        { $$ = make_stmt(@1.first_line, @1.first_column, cc::IfStmt{cc::ExprPtr($3), cc::StmtPtr($5), nullptr}); }
    | TOK_IF '(' expr ')' stmt TOK_ELSE stmt
        { $$ = make_stmt(@1.first_line, @1.first_column, cc::IfStmt{cc::ExprPtr($3), cc::StmtPtr($5), cc::StmtPtr($7)}); }
    ;

while_stmt
    : TOK_WHILE '(' expr ')' stmt
        { $$ = make_stmt(@1.first_line, @1.first_column, cc::WhileStmt{cc::ExprPtr($3), cc::StmtPtr($5)}); }
    ;

for_stmt
    : TOK_FOR '(' for_init expr_opt ';' expr_opt ')' stmt
        { $$ = make_stmt(@1.first_line, @1.first_column, cc::ForStmt{cc::StmtPtr($3), cc::ExprPtr($4), cc::ExprPtr($6), cc::StmtPtr($8)}); }
    ;

for_init
    : var_decl_stmt { $$ = $1; }
    | expr ';'      { $$ = make_stmt(@1.first_line, @1.first_column, cc::ExprStmt{cc::ExprPtr($1)}); }
    | ';'           { $$ = nullptr; }
    ;

return_stmt
    : TOK_RETURN ';'      { $$ = make_stmt(@1.first_line, @1.first_column, cc::ReturnStmt{nullptr}); }
    | TOK_RETURN expr ';' { $$ = make_stmt(@1.first_line, @1.first_column, cc::ReturnStmt{cc::ExprPtr($2)}); }
    ;

expr_stmt
    : expr ';' { $$ = make_stmt(@1.first_line, @1.first_column, cc::ExprStmt{cc::ExprPtr($1)}); }
    | ';'      { $$ = make_stmt(@1.first_line, @1.first_column, cc::ExprStmt{nullptr}); }
    ;

expr_opt
    : /* empty */ { $$ = nullptr; }
    | expr        { $$ = $1; }
    ;

expr
    : TOK_IDENT '=' expr
        {
            $$ = make_expr(@2.first_line, @2.first_column, cc::AssignExpr{std::move(*$1), cc::ExprPtr($3)});
            delete $1;
        }
    | TOK_IDENT TOK_PLUS_ASSIGN expr
        {
            $$ = make_compound_assign(
                {@1.first_line, @1.first_column},
                {@2.first_line, @2.first_column},
                std::move(*$1), cc::BinaryOp::Add, $3);
            delete $1;
        }
    | TOK_IDENT TOK_MINUS_ASSIGN expr
        {
            $$ = make_compound_assign(
                {@1.first_line, @1.first_column},
                {@2.first_line, @2.first_column},
                std::move(*$1), cc::BinaryOp::Sub, $3);
            delete $1;
        }
    | rvalue
        { $$ = $1; }
    ;

rvalue
    : rvalue TOK_OR rvalue      { $$ = make_bin(@2.first_line, @2.first_column, cc::BinaryOp::Or,  $1, $3); }
    | rvalue TOK_AND rvalue     { $$ = make_bin(@2.first_line, @2.first_column, cc::BinaryOp::And, $1, $3); }
    | rvalue TOK_EQ rvalue      { $$ = make_bin(@2.first_line, @2.first_column, cc::BinaryOp::Eq,  $1, $3); }
    | rvalue TOK_NE rvalue      { $$ = make_bin(@2.first_line, @2.first_column, cc::BinaryOp::Ne,  $1, $3); }
    | rvalue '<' rvalue         { $$ = make_bin(@2.first_line, @2.first_column, cc::BinaryOp::Lt,  $1, $3); }
    | rvalue TOK_LE rvalue      { $$ = make_bin(@2.first_line, @2.first_column, cc::BinaryOp::Le,  $1, $3); }
    | rvalue '>' rvalue         { $$ = make_bin(@2.first_line, @2.first_column, cc::BinaryOp::Gt,  $1, $3); }
    | rvalue TOK_GE rvalue      { $$ = make_bin(@2.first_line, @2.first_column, cc::BinaryOp::Ge,  $1, $3); }
    | rvalue '+' rvalue         { $$ = make_bin(@2.first_line, @2.first_column, cc::BinaryOp::Add, $1, $3); }
    | rvalue '-' rvalue         { $$ = make_bin(@2.first_line, @2.first_column, cc::BinaryOp::Sub, $1, $3); }
    | rvalue '*' rvalue         { $$ = make_bin(@2.first_line, @2.first_column, cc::BinaryOp::Mul, $1, $3); }
    | rvalue '/' rvalue         { $$ = make_bin(@2.first_line, @2.first_column, cc::BinaryOp::Div, $1, $3); }
    | rvalue '%' rvalue         { $$ = make_bin(@2.first_line, @2.first_column, cc::BinaryOp::Mod, $1, $3); }
    | '-' rvalue %prec UMINUS   { $$ = make_expr(@1.first_line, @1.first_column, cc::UnaryExpr{cc::UnaryOp::Neg, cc::ExprPtr($2)}); }
    | '!' rvalue                { $$ = make_expr(@1.first_line, @1.first_column, cc::UnaryExpr{cc::UnaryOp::Not, cc::ExprPtr($2)}); }
    | primary_expr              { $$ = $1; }
    ;

primary_expr
    : TOK_INT_LIT
        { $$ = make_expr(@1.first_line, @1.first_column, cc::IntLit{static_cast<std::int64_t>($1)}); }
    | TOK_STR_LIT
        {
            $$ = make_expr(@1.first_line, @1.first_column, cc::StrLit{std::move(*$1)});
            delete $1;
        }
    | TOK_IDENT
        {
            $$ = make_expr(@1.first_line, @1.first_column, cc::VarExpr{std::move(*$1)});
            delete $1;
        }
    | TOK_IDENT '(' arg_list_opt ')'
        {
            $$ = make_expr(@1.first_line, @1.first_column, cc::CallExpr{std::move(*$1), std::move(*$3)});
            delete $1;
            delete $3;
        }
    | TOK_INC TOK_IDENT
        {
            $$ = make_expr(@1.first_line, @1.first_column, cc::IncDecExpr{std::move(*$2), true, false});
            delete $2;
        }
    | TOK_DEC TOK_IDENT
        {
            $$ = make_expr(@1.first_line, @1.first_column, cc::IncDecExpr{std::move(*$2), false, false});
            delete $2;
        }
    | TOK_IDENT TOK_INC
        {
            $$ = make_expr(@1.first_line, @1.first_column, cc::IncDecExpr{std::move(*$1), true, true});
            delete $1;
        }
    | TOK_IDENT TOK_DEC
        {
            $$ = make_expr(@1.first_line, @1.first_column, cc::IncDecExpr{std::move(*$1), false, true});
            delete $1;
        }
    | '(' expr ')'
        { $$ = $2; }
    ;

arg_list_opt
    : /* empty */ { $$ = new std::vector<cc::ExprPtr>(); }
    | arg_list    { $$ = $1; }
    ;

arg_list
    : expr
        {
            $$ = new std::vector<cc::ExprPtr>();
            $$->push_back(cc::ExprPtr($1));
        }
    | arg_list ',' expr
        {
            $1->push_back(cc::ExprPtr($3));
            $$ = $1;
        }
    ;

%%

void yyerror(const char* msg) {
    if (g_parse_error.empty()) {
        g_parse_error = std::format(
            "{}:{}:{}: error: {}",
            g_current_file, yylloc.first_line, yylloc.first_column, msg);
    }
}

namespace cc {

std::expected<Program, std::string> parse_file(const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "r");
    if (!f) {
        return std::unexpected(std::format("error: cannot open file '{}'", path));
    }

    Program program;
    g_parsed_program = &program;
    g_parse_error.clear();
    g_current_file = path;

    yyin = f;
    lexer_reset();

    int rc = yyparse();

    std::fclose(f);
    yyin = nullptr;
    yylex_destroy();
    g_parsed_program = nullptr;

    if (rc != 0 || !g_parse_error.empty()) {
        if (g_parse_error.empty()) {
            return std::unexpected(std::format("{}: error: parse failed", path));
        }
        return std::unexpected(g_parse_error);
    }

    return program;
}

} // namespace cc
