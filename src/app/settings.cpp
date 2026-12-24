#include "app/settings.hpp"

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
	file.close();
	if (!file) throw std::runtime_error("The settings can't be written to " + path.string());
}
} // namespace app
