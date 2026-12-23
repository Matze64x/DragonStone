#pragma once

#include <string>
#include <string_view>

namespace app
{
// only of ASCII letters, which is enough for the names of the game's files
std::string to_lower(std::string_view text);
} // namespace app
