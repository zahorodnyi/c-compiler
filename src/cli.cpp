#include "cli.hpp"

#include <cstdlib>
#include <iostream>
#include <span>
#include <string_view>

namespace cc {

namespace {

void print_usage(std::string_view prog_name) {
    std::cout
        << "Usage: " << prog_name << " [options] <input.c>\n\n"
        << "Options:\n"
        << "  -o <file>     Write output to <file>\n"
        << "  -S            Compile only; emit ARM64 assembly (.s)\n"
        << "  --run         Execute program via the AST interpreter\n"
        << "  --check       Run syntax and semantic analysis only\n"
        << "  --ast         Dump AST in text format\n"
        << "  --ast-json    Dump AST in JSON format\n"
        << "  -h, --help    Show this help message\n"
        << "  -v, --version Show version information\n";
}

} // namespace

std::expected<Options, int> parse_cli(int argc, char* argv[]) {
    if (argc <= 1) {
        print_usage(argv[0]);
        return std::unexpected(EXIT_FAILURE);
    }

    Options opts;
    bool action_set = false;
    auto set_action = [&](Action a) -> bool {
        if (action_set && opts.action != a) {
            std::cerr << "error: conflicting mode options specified\n";
            return false;
        }
        opts.action = a;
        action_set = true;
        return true;
    };

    std::span<char*> args(argv + 1, static_cast<std::size_t>(argc - 1));
    for (std::size_t i = 0; i < args.size(); ++i) {
        std::string_view arg = args[i];

        if (arg == "-h" || arg == "--help") {
            print_usage(argv[0]);
            return std::unexpected(EXIT_SUCCESS);
        }
        if (arg == "-v" || arg == "--version") {
            std::cout << "c-compiler 0.1.0\n";
            return std::unexpected(EXIT_SUCCESS);
        }
        if (arg == "-S") {
            if (!set_action(Action::EmitAsm)) return std::unexpected(EXIT_FAILURE);
        } else if (arg == "--run") {
            if (!set_action(Action::Run)) return std::unexpected(EXIT_FAILURE);
        } else if (arg == "--check") {
            if (!set_action(Action::Check)) return std::unexpected(EXIT_FAILURE);
        } else if (arg == "--ast") {
            if (!set_action(Action::DumpAst)) return std::unexpected(EXIT_FAILURE);
        } else if (arg == "--ast-json") {
            if (!set_action(Action::DumpAstJson)) return std::unexpected(EXIT_FAILURE);
        } else if (arg == "-o") {
            if (i + 1 >= args.size()) {
                std::cerr << "error: missing filename after '-o'\n";
                return std::unexpected(EXIT_FAILURE);
            }
            opts.output_file = args[++i];
        } else if (arg.starts_with('-')) {
            std::cerr << "error: unknown option '" << arg << "'\n";
            return std::unexpected(EXIT_FAILURE);
        } else {
            if (!opts.input_file.empty()) {
                std::cerr << "error: multiple input files specified\n";
                return std::unexpected(EXIT_FAILURE);
            }
            opts.input_file = std::string(arg);
        }
    }

    if (opts.input_file.empty()) {
        std::cerr << "error: no input file\n";
        return std::unexpected(EXIT_FAILURE);
    }

    return opts;
}

} // namespace cc
