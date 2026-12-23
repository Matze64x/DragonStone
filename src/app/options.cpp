#include "app/options.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <string_view>

namespace app
{
const char* const usage =
	"Options:\n"
	"  --game <directory>   where the game is installed, instead of the one that the program finds\n"
	"  --model <name>       show the first of the game's models whose name contains <name>\n"
	"  --animation <name>   and its first animation whose name contains <name>\n"
	"  --time <seconds>     at this time instead of moving\n"
	"  --gpu <name>         use the GPU whose name contains <name>\n"
	"  --window <w>,<h>     the size of the window\n"
	"  --user-data <directory>  where saved games, settings and the log are\n"
	"  --input <file>       plays mouse and keyboard input from a file, for automated checks (see input_script.hpp)\n"
	"  --validation         enable the Vulkan validation layer\n"
	"  --frames <count>     quit after <count> frames\n"
	"  --screenshot <file>  write the last frame as a PPM image; needs --frames\n"
	"  --help               show this text\n";

namespace
{
constexpr std::array<std::string_view, 10> options_with_value{"--game", "--model", "--animation", "--time", "--gpu", "--window", "--user-data", "--input", "--frames", "--screenshot"};
constexpr uint32_t max_frame_count = 1000000;
constexpr uint32_t min_window_size = 240;
constexpr uint32_t max_window_size = 16384;

std::optional<uint32_t> parse_number(std::string_view text, uint32_t min, uint32_t max)
{
	uint32_t value = 0;
	const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
	if (error != std::errc() || end != text.data() + text.size() || value < min || value > max) return std::nullopt;
	return value;
}

std::optional<float> parse_time(std::string_view text)
{
	float value = 0.0f;
	const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
	if (error != std::errc() || end != text.data() + text.size() || !std::isfinite(value) || value < 0.0f) return std::nullopt;
	return value;
}

std::optional<std::array<uint32_t, 2>> parse_window_size(std::string_view text)
{
	const std::size_t separator = text.find(',');
	if (separator == std::string_view::npos) return std::nullopt;
	const std::optional<uint32_t> width = parse_number(text.substr(0, separator), min_window_size, max_window_size);
	const std::optional<uint32_t> height = parse_number(text.substr(separator + 1), min_window_size, max_window_size);
	if (!width || !height) return std::nullopt;
	return std::array{*width, *height};
}
} // namespace

std::expected<Options, std::string> parse_options(std::span<const char* const> arguments)
{
	Options options;
	for (std::size_t i = 0; i < arguments.size(); i++)
	{
		const std::string_view name = arguments[i];
		if (name == "--help") options.show_help = true;
		else if (name == "--validation") options.validation = true;
		else if (std::ranges::contains(options_with_value, name))
		{
			if (++i == arguments.size()) return std::unexpected(std::string(name) + " needs a value");
			const std::string_view value = arguments[i];
			if (name == "--game") options.game_directory = value;
			else if (name == "--model") options.model_name = value;
			else if (name == "--animation") options.animation_name = value;
			else if (name == "--gpu") options.gpu_name = value;
			else if (name == "--user-data") options.user_directory = value;
			else if (name == "--input") options.input_path = value;
			else if (name == "--screenshot") options.screenshot_path = value;
			else if (name == "--time")
			{
				options.animation_time = parse_time(value);
				if (!options.animation_time) return std::unexpected("--time needs a number of seconds, not \"" + std::string(value) + "\"");
			}
			else if (name == "--window")
			{
				options.window_size = parse_window_size(value);
				if (!options.window_size) return std::unexpected("--window needs a size like 1280,720, not \"" + std::string(value) + "\"");
			}
			else
			{
				options.frame_limit = parse_number(value, 1, max_frame_count);
				if (!options.frame_limit) return std::unexpected("--frames needs a positive number, not \"" + std::string(value) + "\"");
			}
		}
		else return std::unexpected("Unknown option \"" + std::string(name) + "\"");
	}
	if (options.screenshot_path && !options.frame_limit) return std::unexpected("--screenshot needs --frames");
	return options;
}
} // namespace app
