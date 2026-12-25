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
	"  --level <name>       start in the first of the game's levels whose name contains <name>\n"
	"  --fly                fly through the level instead of walking\n"
	"  --at <x>,<y>,<z>     at this place, in meters\n"
	"  --look <yaw>,<pitch> in this direction, in degrees\n"
	"  --effect <names>     with --fly: shows these effects again and again, such as FireBall_Impact,MagicMissile_Travel\n"
	"  --original-effects   with --effect: as they are in the original\n"
	"  --light <name>       with this light of the level, such as night\n"
	"  --host               let others join this game\n"
	"  --join <address>     join the game there with the hero of the newest saved game\n"
	"  --model <name>       show the first of the game's models whose name contains <name> instead\n"
	"  --animation <name>   and its first animation whose name contains <name>\n"
	"  --time <seconds>     at this time instead of moving\n"
	"  --gpu <name>         use the GPU whose name contains <name>\n"
	"  --window <w>,<h>     the size of the window\n"
	"  --user-data <directory>  where saved games, settings and the log are\n"
	"  --update-url <url>   look for updates there, to try them out\n"
	"  --input <file>       plays mouse and keyboard input from a file, for automated checks (see input_script.hpp)\n"
	"  --profile            tell at the end what took how long\n"
	"  --validation         enable the Vulkan validation layer\n"
	"  --frames <count>     quit after <count> frames\n"
	"  --screenshot <file>  write the last frame as a PPM image; needs --frames\n"
	"  --crash <kind>       crash after some frames, to try out the report: error, thread, graphics, memory or abort\n"
	"  --help               show this text\n";

namespace
{
constexpr std::array<std::string_view, 18> options_with_value{"--join", "--game", "--effect", "--light", "--level", "--at", "--look", "--model", "--animation", "--time", "--gpu", "--window", "--user-data", "--update-url", "--input", "--frames", "--screenshot", "--crash"};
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

std::optional<float> parse_float(std::string_view text)
{
	float value = 0.0f;
	const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
	if (error != std::errc() || end != text.data() + text.size() || !std::isfinite(value)) return std::nullopt;
	return value;
}

// numbers with commas in between
template<std::size_t N>
std::optional<std::array<float, N>> parse_floats(std::string_view text)
{
	std::array<float, N> values;
	for (std::size_t i = 0; i < N; i++)
	{
		const std::size_t end = i + 1 < N ? text.find(',') : text.size();
		if (end == std::string_view::npos) return std::nullopt;
		const std::optional<float> value = parse_float(text.substr(0, end));
		if (!value) return std::nullopt;
		values[i] = *value;
		text.remove_prefix(std::min(end + 1, text.size()));
	}
	return values;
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
		else if (name == "--profile") options.profiles = true;
		else if (name == "--host") options.is_open = true;
		else if (name == "--fly") options.flies = true;
		else if (name == "--original-effects") options.shows_original_effects = true;
		else if (std::ranges::contains(options_with_value, name))
		{
			if (++i == arguments.size()) return std::unexpected(std::string(name) + " needs a value");
			const std::string_view value = arguments[i];
			if (name == "--game") options.game_directory = value;
			else if (name == "--join") options.join_address = value;
			else if (name == "--model") options.model_name = value;
			else if (name == "--animation") options.animation_name = value;
			else if (name == "--gpu") options.gpu_name = value;
			else if (name == "--user-data") options.user_directory = value;
			else if (name == "--update-url") options.update_url = value;
			else if (name == "--input") options.input_path = value;
			else if (name == "--screenshot") options.screenshot_path = value;
			else if (name == "--level") options.level_name = value;
			else if (name == "--effect") options.effect_names = value;
			else if (name == "--light") options.lighting_name = value;
			else if (name == "--crash")
			{
				constexpr std::array<std::string_view, 5> kinds{"error", "thread", "graphics", "memory", "abort"};
				const auto kind = std::ranges::find(kinds, value);
				if (kind == kinds.end()) return std::unexpected("--crash needs error, thread, graphics, memory or abort, not \"" + std::string(value) + "\"");
				options.crash_kind = Options::CrashKind(kind - kinds.begin());
			}
			else if (name == "--at")
			{
				options.position = parse_floats<3>(value);
				if (!options.position) return std::unexpected("--at needs three numbers like 10,-20,5, not \"" + std::string(value) + "\"");
			}
			else if (name == "--look")
			{
				options.direction = parse_floats<2>(value);
				if (!options.direction) return std::unexpected("--look needs two numbers like 90,-10, not \"" + std::string(value) + "\"");
			}
			else if (name == "--time")
			{
				options.animation_time = parse_float(value);
				if (!options.animation_time || *options.animation_time < 0.0f) return std::unexpected("--time needs a number of seconds, not \"" + std::string(value) + "\"");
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
