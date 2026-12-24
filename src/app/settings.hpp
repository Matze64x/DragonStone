#pragma once

#include <filesystem>
#include <optional>

namespace app
{
// What the program remembers for the user, in a text file with a "name=value" per line.
struct Settings
{
	std::optional<std::filesystem::path> game_directory;
	// whether an installed program looks for newer versions and installs them
	bool updates_automatically = true;
	bool is_fullscreen = false;
	// from 0 to 1
	float music_volume = 0.8f;
	float speech_volume = 1.0f;
	float effect_volume = 0.8f;
};

// the usual settings if there is no file yet; unknown lines are ignored
Settings load_settings(const std::filesystem::path& path);
// throws a std::runtime_error if it can't be written
void save_settings(const Settings& settings, const std::filesystem::path& path);
} // namespace app
