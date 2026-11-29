#pragma once

#include "ast.hpp"

#include <iosfwd>

namespace cc {

void emit_arm64_asm(const Program& program, std::ostream& out);

} // namespace cc
