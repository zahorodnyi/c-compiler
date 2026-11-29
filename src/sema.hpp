#pragma once

#include "ast.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace cc {

std::vector<std::string> check_semantics(const Program& program, std::string_view filename);

} // namespace cc
