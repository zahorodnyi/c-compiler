%{
#include "ast.hpp"
#include "parser.tab.hpp"

#include <cstdlib>
#include <sstream>
#include <string>

extern void yyerror(const char* msg);

namespace {

int g_column = 1;

void advance_location(const char* text, int len) {
    yylloc.first_line = yylineno;
    yylloc.first_column = g_column;
    for (int i = 0; i < len; ++i) {
        if (text[i] == '\n') {
            g_column = 1;
        } else {
            ++g_column;
        }
    }
    yylloc.last_line = yylineno;
    yylloc.last_column = (g_column > 1) ? (g_column - 1) : 1;
}

std::string unescape_string(const char* raw, int len) {
    std::string out;
    out.reserve(static_cast<std::size_t>(len));
    for (int i = 1; i < len - 1; ++i) {
        if (raw[i] == '\\' && i + 1 < len - 1) {
            ++i;
            switch (raw[i]) {
                case 'n':  out += '\n'; break;
                case 't':  out += '\t'; break;
                case 'r':  out += '\r'; break;
                case '0':  out += '\0'; break;
                case '\\': out += '\\'; break;
                case '"':  out += '"'; break;
                default:   out += raw[i]; break;
            }
        } else {
            out += raw[i];
        }
    }
    return out;
}

} // namespace

void lexer_reset(const char*) {
    yylineno = 1;
    g_column = 1;
}

#define YY_USER_ACTION advance_location(yytext, yyleng);
%}

%option noyywrap nounput noinput yylineno

%x COMMENT

%%

^[ \t]*#[^\n]*          { /* skip preprocessor directives such as #include */ }
"//".*                  { /* skip single-line comment */ }

"/*"                    { BEGIN(COMMENT); }
<COMMENT>"*/"           { BEGIN(INITIAL); }
<COMMENT>[^*\n]+        { /* skip comment body */ }
<COMMENT>"*"            { /* skip lone star */ }
<COMMENT>\n             { /* newline tracked via YY_USER_ACTION + yylineno */ }
<COMMENT><<EOF>>        {
                            BEGIN(INITIAL);
                            yyerror("unterminated block comment");
                            return 0;
                        }

[ \t\r\n]+              { /* skip whitespace */ }

"int"                   { return TOK_INT; }
"void"                  { return TOK_VOID; }
"if"                    { return TOK_IF; }
"else"                  { return TOK_ELSE; }
"while"                 { return TOK_WHILE; }
"for"                   { return TOK_FOR; }
"return"                { return TOK_RETURN; }

"=="                    { return TOK_EQ; }
"!="                    { return TOK_NE; }
"<="                    { return TOK_LE; }
">="                    { return TOK_GE; }
"&&"                    { return TOK_AND; }
"||"                    { return TOK_OR; }
"+="                    { return TOK_PLUS_ASSIGN; }
"-="                    { return TOK_MINUS_ASSIGN; }
"++"                    { return TOK_INC; }
"--"                    { return TOK_DEC; }

"0"[xX][0-9a-fA-F]+     {
                            yylval.int_val = std::strtoll(yytext, nullptr, 16);
                            return TOK_INT_LIT;
                        }
[0-9]+                  {
                            yylval.int_val = std::strtoll(yytext, nullptr, 10);
                            return TOK_INT_LIT;
                        }
\'([^'\\\n]|\\.)\'      {
                            std::string s = unescape_string(yytext, yyleng);
                            yylval.int_val = s.empty() ? 0 : static_cast<unsigned char>(s[0]);
                            return TOK_INT_LIT;
                        }
\"([^"\\\n]|\\.)*\"     {
                            yylval.str_val = new std::string(unescape_string(yytext, yyleng));
                            return TOK_STR_LIT;
                        }

[a-zA-Z_][a-zA-Z0-9_]*  {
                            yylval.str_val = new std::string(yytext, static_cast<std::size_t>(yyleng));
                            return TOK_IDENT;
                        }

[+\-*/%<>=!;(),{}]      { return static_cast<unsigned char>(yytext[0]); }

.                       {
                            std::ostringstream oss;
                            oss << "unexpected character '" << yytext[0] << "'";
                            std::string err = oss.str();
                            yyerror(err.c_str());
                            return 256;
                        }

%%
