#include "world/traps.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <utility>

#include "formats/error.hpp"
#include "formats/text.hpp"
#include "world/xml_values.hpp"

namespace world
{
namespace
{
// the words of a line, without what comes after "//"
std::vector<std::string> split(std::string_view line)
{
	line = line.substr(0, line.find("//"));
	std::vector<std::string> words;
	constexpr std::string_view spaces = " \t\r:";
	while (true)
	{
		line.remove_prefix(std::min(line.find_first_not_of(spaces), line.size()));
		if (line.empty()) return words;
		const std::size_t end = std::min(line.find_first_of(spaces), line.size());
		words.push_back(formats::to_lower(line.substr(0, end)));
		line.remove_prefix(end);
	}
}

int to_stage(float number)
{
	constexpr float max_stage = 1000.0f;
	return int(std::clamp(number, 0.0f, max_stage));
}

// "frame <stage>: <what> ..."
std::optional<TrapStep> parse_step(std::span<const std::string> words)
{
	using Kind = TrapStep::Kind;
	constexpr std::array<std::pair<std::string_view, Kind>, 8> kinds{{{"unlockdoor", Kind::UnlockDoor}, {"lockdoor", Kind::LockDoor}, {"opendoor", Kind::OpenDoor}, {"closedoor", Kind::CloseDoor}, {"shootprojectile", Kind::Shoot}, {"applystatuseffect", Kind::Harm}, {"executeframe", Kind::Run}, {"breaktrap", Kind::Break}}};
	constexpr std::size_t first_parameter = 3;
	if (words.size() <= first_parameter || words[0] != "frame") return std::nullopt;
	const auto kind = std::ranges::find(kinds, std::string_view(words[2]), &std::pair<std::string_view, Kind>::first);
	if (kind == kinds.end()) return std::nullopt;
	const std::span<const std::string> parameters = words.subspan(first_parameter);
	const auto get_number = [&](std::size_t index) { return index < parameters.size() ? std::max(parse_float(parameters[index]), 0.0f) : 0.0f; };
	TrapStep step{.stage = to_stage(parse_float(words[1])), .kind = kind->second, .name = parameters[0], .delay = get_number(1)};
	if (step.kind == Kind::Shoot)
	{
		if (parameters.size() < 3) return std::nullopt;
		step.damage = get_number(0);
		step.speed = get_number(1);
		step.name = parameters[2];
		step.delay = get_number(3);
	}
	else if (step.kind == Kind::Harm)
	{
		step.seconds = get_number(1);
		step.damage = get_number(2);
		step.delay = get_number(3);
	}
	else if (step.kind == Kind::Run)
	{
		step.next_stage = to_stage(get_number(1));
		step.delay = get_number(2);
	}
	return step;
}
} // namespace

Traps parse_traps(std::string_view text)
{
	Traps traps;
	Trap* current = nullptr;
	while (!text.empty())
	{
		const std::size_t end = std::min(text.find('\n'), text.size());
		const std::vector<std::string> words = split(text.substr(0, end));
		text.remove_prefix(std::min(end + 1, text.size()));
		if (words.empty()) continue;
		if (words[0] == "trap" && words.size() > 1) current = &(traps[words[1]] = {});
		else if (words[0] == "end") current = nullptr;
		else if (current)
		{
			try
			{
				if (std::optional<TrapStep> step = parse_step(words)) current->push_back(std::move(*step));
			}
			catch (const formats::FormatError&)
			{
				// a number that is none
			}
		}
	}
	return traps;
}

Traps load_traps(const formats::GameFiles& files, Episode episode)
{
	const formats::GameFiles::Entry* const entry = files.find(get_episode_directory(episode) + "/traps.txt");
	if (!entry) return {};
	const std::vector<std::byte> data = files.read(*entry);
	return parse_traps({reinterpret_cast<const char*>(data.data()), data.size()});
}
} // namespace world
