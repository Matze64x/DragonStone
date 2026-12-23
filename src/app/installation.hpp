#pragma once

#include <expected>
#include <filesystem>
#include <string>
#include <vector>

namespace app
{
// The directory of the game (the one with "Data") in or around the one that was chosen. The error is a message for the user.
std::expected<std::filesystem::path, std::string> find_game_in(const std::filesystem::path& chosen);

// where the game is installed, from the usual places and what installers have registered in Windows; without duplicates
std::vector<std::filesystem::path> find_installations();
} // namespace app
