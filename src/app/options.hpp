#pragma once

#include <array>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>

namespace app
{
struct Options
{
	bool show_help = false;
	bool validation = false;
	bool profiles = false;
	std::string gpu_name;
	// where the game is installed
	std::optional<std::string> game_directory;
	// flies through a level instead of walking
	bool flies = false;
	// what the game starts with: a part of the name of a level, where the character or camera is, and its yaw and pitch in degrees
	std::string level_name;
	std::optional<std::array<float, 3>> position;
	std::optional<std::array<float, 2>> direction;
	std::string lighting_name;
	// Shows these effects again and again in front of the camera, with commas between their names; only while flying. They can be shown as they are in the original.
	std::string effect_names;
	bool shows_original_effects = false;
	// what the model viewer starts with instead: a part of the name of a model and of one of its animations
	std::string model_name;
	std::string animation_name;
	// the animation stays at this time, in seconds
	std::optional<float> animation_time;
	// for saved games, settings and the log, instead of the usual one
	std::optional<std::string> user_directory;
	// Where updates come from instead of the usual address, for trying them out. The program looks for them there even if it isn't
	// installed.
	std::optional<std::string> update_url;
	// lets others join the game that begins; or the address of a game to join, with the hero of the newest saved game
	bool is_open = false;
	std::string join_address;
	// input that is given automatically, see InputScript
	std::optional<std::string> input_path;
	// in window coordinates
	std::optional<std::array<uint32_t, 2>> window_size;
	// quits after this many drawn frames, for automated checks
	std::optional<uint32_t> frame_limit;
	// written from the last frame before quitting, so it needs a frame limit
	std::optional<std::string> screenshot_path;
	// to try out how a crash is reported
	enum class CrashKind : uint8_t
	{
		Error,
		// the same, but in another thread
		Thread,
		Graphics,
		Memory,
		Abort
	};
	std::optional<CrashKind> crash_kind;

	// nobody is there to answer questions
	bool is_automated() const { return frame_limit || input_path; }
};

extern const char* const usage;

// the arguments without the program's name; the error is a message for the user
std::expected<Options, std::string> parse_options(std::span<const char* const> arguments);
} // namespace app
