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
	std::string gpu_name;
	// where the game is installed
	std::optional<std::string> game_directory;
	// for saved games, settings and the log, instead of the usual one
	std::optional<std::string> user_directory;
	// input that is given automatically, see InputScript
	std::optional<std::string> input_path;
	// in window coordinates
	std::optional<std::array<uint32_t, 2>> window_size;
	// quits after this many drawn frames, for automated checks
	std::optional<uint32_t> frame_limit;
	// written from the last frame before quitting, so it needs a frame limit
	std::optional<std::string> screenshot_path;

	// nobody is there to answer questions
	bool is_automated() const { return frame_limit || input_path; }
};

extern const char* const usage;

// the arguments without the program's name; the error is a message for the user
std::expected<Options, std::string> parse_options(std::span<const char* const> arguments);
} // namespace app
