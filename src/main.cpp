#include "ast.hpp"
#include "cli.hpp"
#include "codegen.hpp"
#include "interp.hpp"
#include "parser.hpp"
#include "sema.hpp"

#include <cstdlib>
#include <fstream>
#include <iostream>

int main(int argc, char* argv[]) {
    auto opts = cc::parse_cli(argc, argv);
    if (!opts) {
        return opts.error();
    }

    auto program = cc::parse_file(opts->input_file);
    if (!program) {
        std::cerr << program.error() << "\n";
        return EXIT_FAILURE;
    }

    auto write_output = [&](auto&& fn) -> int {
        if (opts->output_file.empty()) {
            fn(std::cout);
            return EXIT_SUCCESS;
        }
        std::ofstream out(opts->output_file);
        if (!out) {
            std::cerr << "error: cannot write to '" << opts->output_file << "'\n";
            return EXIT_FAILURE;
        }
        fn(out);
        return EXIT_SUCCESS;
    };

    if (opts->action == cc::Action::DumpAst) {
        return write_output([&](std::ostream& out) { cc::dump_ast_text(*program, out); });
    }
    if (opts->action == cc::Action::DumpAstJson) {
        return write_output([&](std::ostream& out) { cc::dump_ast_json(*program, out); });
    }

    if (auto errors = cc::check_semantics(*program, opts->input_file); !errors.empty()) {
        for (const auto& err : errors) {
            std::cerr << err << "\n";
        }
        return EXIT_FAILURE;
    }

    switch (opts->action) {
        case cc::Action::Check:
            return EXIT_SUCCESS;

        case cc::Action::Run: {
            auto rc = cc::run_program(*program, opts->input_file, std::cout);
            if (!rc) {
                std::cerr << rc.error() << "\n";
                return EXIT_FAILURE;
            }
            return *rc;
        }

        case cc::Action::EmitAsm:
            return write_output([&](std::ostream& out) { cc::emit_arm64_asm(*program, out); });

        case cc::Action::Compile: {
            std::string out_bin = opts->output_file.empty() ? "a.out" : opts->output_file;
            if (auto res = cc::compile_executable(*program, out_bin); !res) {
                std::cerr << res.error() << "\n";
                return EXIT_FAILURE;
            }
            return EXIT_SUCCESS;
        }

        default:
            return EXIT_FAILURE;
    }
}
