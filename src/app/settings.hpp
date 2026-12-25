#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

#include "app/key_bindings.hpp"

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
	float brightness = 1.0f;
	float mouse_speed = 1.0f;
	// the mouse is moved like the stick of a plane
	bool inverts_mouse = false;
	KeyMap keys = get_usual_keys();
	// for playing with others: how they see this player, and whose game it was
	std::string player_name = "Player";
	std::string last_address;
	// by which a host knows this computer again; 0 if there is none yet
	uint64_t player_key = 0;
};

// the usual settings if there is no file yet; unknown lines are ignored
Settings load_settings(const std::filesystem::path& path);
// throws a std::runtime_error if it can't be written
void save_settings(const Settings& settings, const std::filesystem::path& path);
} // namespace app
