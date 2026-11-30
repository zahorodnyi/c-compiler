#pragma once

#include <expected>
#include <string>

namespace cc {

enum class Action {
    Compile,
    EmitAsm,
    Run,
    Check,
    DumpAst,
    DumpAstJson,
};

struct Options {
    Action action = Action::Compile;
    std::string input_file;
    std::string output_file;
};

std::expected<Options, int> parse_cli(int argc, char* argv[]);

} // namespace cc
