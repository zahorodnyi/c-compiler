#pragma once

#include "ast.hpp"

#include <expected>
#include <string>

namespace cc {

std::expected<Program, std::string> parse_file(const std::string& path);

} // namespace cc
