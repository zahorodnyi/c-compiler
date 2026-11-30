#pragma once

#include "ast.hpp"

#include <expected>
#include <iosfwd>
#include <string>

namespace cc {

void emit_arm64_asm(const Program& program, std::ostream& out);

std::expected<void, std::string> compile_executable(
    const Program& program,
    const std::string& output_path);

} // namespace cc
