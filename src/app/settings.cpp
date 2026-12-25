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
constexpr std::string_view inverts_mouse_prefix = "inverts_mouse=";
constexpr std::string_view player_name_prefix = "player_name=";
constexpr std::string_view last_address_prefix = "last_address=";
constexpr std::string_view player_key_prefix = "player_key=";
// followed by KeyActionInfo::id; the value is one key or two of them
constexpr std::string_view key_prefix = "key_";

struct Volume
{
	std::string_view prefix;
	float Settings::* value;
	int min = 0;
	int max = 100;
};
// in percent
constexpr std::array<Volume, 5> volumes{{{"music=", &Settings::music_volume}, {"speech=", &Settings::speech_volume}, {"effects=", &Settings::effect_volume}, {"brightness=", &Settings::brightness, 50, 150}, {"mouse_speed=", &Settings::mouse_speed, 20, 300}}};

// such as "menu=27" or "forward=268435482,1073741906"
void read_keys(std::string_view text, KeyMap& keys)
{
	const std::size_t separator = text.find('=');
	const auto action = std::ranges::find(key_actions, text.substr(0, separator), &KeyActionInfo::id);
	if (separator == std::string_view::npos || action == key_actions.end()) return;
	std::array<KeyCode, 2> values{};
	const char* const end = text.data() + text.size();
	const std::from_chars_result first = std::from_chars(text.data() + separator + 1, end, values[0]);
	if (first.ec != std::errc()) return;
	if (first.ptr != end && std::from_chars(first.ptr + 1, end, values[1]).ec != std::errc()) return;
	// nobody could get to the options in a game without it
	if (action == key_actions.begin() && values == std::array<KeyCode, 2>{}) return;
	keys[std::size_t(action - key_actions.begin())] = values;
}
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
		if (line.starts_with(inverts_mouse_prefix)) settings.inverts_mouse = line.substr(inverts_mouse_prefix.size()) == "1";
		if (line.starts_with(player_name_prefix)) settings.player_name = line.substr(player_name_prefix.size());
		if (line.starts_with(player_key_prefix)) std::from_chars(line.data() + player_key_prefix.size(), line.data() + line.size(), settings.player_key);
		if (line.starts_with(last_address_prefix)) settings.last_address = line.substr(last_address_prefix.size());
		if (line.starts_with(key_prefix)) read_keys(std::string_view(line).substr(key_prefix.size()), settings.keys);
		for (const Volume& volume : volumes)
		{
			if (!line.starts_with(volume.prefix)) continue;
			int percent = 0;
			if (std::from_chars(line.data() + volume.prefix.size(), line.data() + line.size(), percent).ec == std::errc()) settings.*volume.value = float(std::clamp(percent, volume.min, volume.max)) / 100.0f;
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
	file << inverts_mouse_prefix << (settings.inverts_mouse ? 1 : 0) << '\n';
	if (settings.player_key != 0) file << player_key_prefix << settings.player_key << '\n';
	file << player_name_prefix << settings.player_name << '\n';
	if (!settings.last_address.empty()) file << last_address_prefix << settings.last_address << '\n';
	for (std::size_t i = 0; i < key_action_count; i++)
	{
		// so that others can change later
		if (settings.keys[i] != key_actions[i].usual_keys) file << key_prefix << key_actions[i].id << '=' << settings.keys[i][0] << ',' << settings.keys[i][1] << '\n';
	}
	file.close();
	if (!file) throw std::runtime_error("The settings can't be written to " + path.string());
}
} // namespace app
