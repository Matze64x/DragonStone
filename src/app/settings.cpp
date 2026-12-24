#include "app/settings.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>

namespace app
{
namespace
{
constexpr std::string_view game_directory_prefix = "game_directory=";
constexpr std::string_view updates_prefix = "updates=";
constexpr std::string_view fullscreen_prefix = "fullscreen=";

struct Volume
{
	std::string_view prefix;
	float Settings::* value;
};
// in percent
constexpr std::array<Volume, 3> volumes{{{"music=", &Settings::music_volume}, {"speech=", &Settings::speech_volume}, {"effects=", &Settings::effect_volume}}};
} // namespace

Settings load_settings(const std::filesystem::path& path)
{
	Settings settings;
	std::ifstream file(path);
	std::string line;
	while (std::getline(file, line))
	{
		if (line.starts_with(updates_prefix)) settings.updates_automatically = line.substr(updates_prefix.size()) != "0";
		if (line.starts_with(fullscreen_prefix)) settings.is_fullscreen = line.substr(fullscreen_prefix.size()) == "1";
		for (const Volume& volume : volumes)
		{
			if (!line.starts_with(volume.prefix)) continue;
			int percent = 0;
			if (std::from_chars(line.data() + volume.prefix.size(), line.data() + line.size(), percent).ec == std::errc()) settings.*volume.value = float(std::clamp(percent, 0, 100)) / 100.0f;
		}
		if (!line.starts_with(game_directory_prefix)) continue;
		try
		{
			settings.game_directory = line.substr(game_directory_prefix.size());
		}
		catch (const std::system_error&)
		{
			// not UTF-8; the player is asked for it again
		}
	}
	return settings;
}

void save_settings(const Settings& settings, const std::filesystem::path& path)
{
	std::error_code error;
	std::filesystem::create_directories(path.parent_path(), error);
	std::ofstream file(path);
	if (settings.game_directory) file << game_directory_prefix << settings.game_directory->string() << '\n';
	file << updates_prefix << (settings.updates_automatically ? 1 : 0) << '\n';
	file << fullscreen_prefix << (settings.is_fullscreen ? 1 : 0) << '\n';
	for (const Volume& volume : volumes) file << volume.prefix << std::lround(settings.*volume.value * 100.0f) << '\n';
	file.close();
	if (!file) throw std::runtime_error("The settings can't be written to " + path.string());
}
} // namespace app
