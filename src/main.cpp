#include "ast.hpp"
#include "cli.hpp"
#include "codegen.hpp"
#include "frontend.hpp"
#include "interp.hpp"
#include "sema.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace {

int assemble_and_link(const std::string& asm_path, const std::string& out_bin) {
    pid_t pid = fork();
    if (pid < 0) {
        std::cerr << "error: failed to spawn assembler process\n";
        return EXIT_FAILURE;
    }
    if (pid == 0) {
        std::vector<char*> args;
        std::string clang_bin = "clang";
        std::string flag_o = "-o";
        std::string asm_arg = asm_path;
        std::string out_arg = out_bin;
        args.push_back(clang_bin.data());
        args.push_back(asm_arg.data());
        args.push_back(flag_o.data());
        args.push_back(out_arg.data());
        args.push_back(nullptr);
        execvp(args[0], args.data());
        _exit(127);
    }

    int status = 0;
    if (waitpid(pid, &status, 0) < 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        std::cerr << "error: assembler/linker failed\n";
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}

} // namespace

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

    auto errors = cc::check_semantics(*program, opts->input_file);
    if (!errors.empty()) {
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
            auto tmp_asm = std::filesystem::temp_directory_path() /
                           ("c_compiler_" + std::to_string(getpid()) + ".s");
            {
                std::ofstream asm_out(tmp_asm);
                if (!asm_out) {
                    std::cerr << "error: cannot create temporary assembly file\n";
                    return EXIT_FAILURE;
                }
                cc::emit_arm64_asm(*program, asm_out);
            }
            int rc = assemble_and_link(tmp_asm.string(), out_bin);
            std::error_code ec;
            std::filesystem::remove(tmp_asm, ec);
            return rc;
        }

        default:
            return EXIT_FAILURE;
    }
}
