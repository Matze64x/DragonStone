#pragma once

#include <string>
#include <string_view>

namespace formats
{
// only the letters of ASCII; the game's names have no others
std::string to_lower(std::string_view text);
// how the names of files are compared: with small letters and "/" between directories
std::string normalize_path(std::string_view path);
} // namespace formats
