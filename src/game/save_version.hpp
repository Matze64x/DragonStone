#pragma once

#include <cstdint>

namespace game
{
// Has to be raised whenever older saved games can't be continued anymore. Releases tell it, so that an update that loses them asks first. It is better to keep reading them: then only
// the version of the format in save_file.cpp changes.
inline constexpr uint64_t save_version = 1;
} // namespace game
