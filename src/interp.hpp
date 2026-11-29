#pragma once

#include "ast.hpp"

#include <expected>
#include <iosfwd>
#include <string>
#include <string_view>

namespace cc {

std::expected<int, std::string> run_program(
    const Program& program,
    std::string_view filename,
    std::ostream& out);

} // namespace cc
