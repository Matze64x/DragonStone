#include "world/factions.hpp"

#include <algorithm>
#include <limits>
#include <optional>

#include "formats/text.hpp"
#include "formats/xml_document.hpp"
#include "world/xml_values.hpp"

namespace world
{
namespace
{
// some have a space at the end, but only in one of the places
std::string normalize(std::string_view name)
{
	const std::size_t end = name.find_last_not_of(' ');
	return formats::to_lower(end == std::string_view::npos ? std::string_view() : name.substr(0, end + 1));
}
} // namespace

void Factions::add_parent(std::string_view group, std::string_view parent)
{
	parents[normalize(group)].push_back(normalize(parent));
}

void Factions::set_attitude(std::string_view first, std::string_view second, int attitude)
{
	attitudes.insert_or_assign({normalize(first), normalize(second)}, std::clamp(attitude, hostile, friendly));
}

std::vector<std::pair<std::string, int>> Factions::get_line(std::string_view group) const
{
	std::vector<std::pair<std::string, int>> line{{normalize(group), 0}};
	for (std::size_t i = 0; i < line.size(); i++)
	{
		const auto found = parents.find(line[i].first);
		if (found == parents.end()) continue;
		const int distance = line[i].second + 1;
		for (const std::string& parent : found->second)
		{
			// the data could have circles
			if (std::ranges::none_of(line, [&](const auto& entry) { return entry.first == parent; })) line.emplace_back(parent, distance);
		}
	}
	return line;
}

int Factions::get_attitude(std::string_view first, std::string_view second) const
{
	const std::vector<std::pair<std::string, int>> first_line = get_line(first);
	const std::vector<std::pair<std::string, int>> second_line = get_line(second);
	int best_distance = std::numeric_limits<int>::max();
	int attitude = neutral;
	for (const auto& [first_group, first_distance] : first_line)
	{
		for (const auto& [second_group, second_distance] : second_line)
		{
			const int distance = first_distance + second_distance;
			if (distance >= best_distance) continue;
			const auto rule = attitudes.find({first_group, second_group});
			if (rule == attitudes.end() && first_group != second_group) continue;
			best_distance = distance;
			attitude = rule == attitudes.end() ? friendly : rule->second;
		}
	}
	return attitude;
}

bool Factions::belongs_to(std::string_view group, std::string_view parent) const
{
	const std::string name = normalize(parent);
	return std::ranges::any_of(get_line(group), [&](const auto& entry) { return entry.first == name; });
}

Factions load_factions(const formats::GameFiles& files, Episode episode)
{
	Factions factions;
	const std::optional<formats::XmlDocument> document = read_xml(files, get_episode_directory(episode) + "/rpgstats_alignments.xml");
	const std::optional<formats::XmlElement> root = document ? document->get_root().find_child("Alignments") : std::nullopt;
	if (!root) return factions;
	if (const std::optional<formats::XmlElement> rules = root->find_child("Rules"))
	{
		for (const formats::XmlElement rule : rules->get_children()) factions.set_attitude(get_attribute(rule, "First"), get_attribute(rule, "Second"), int(parse_float(get_attribute(rule, "Value"))));
	}
	if (const std::optional<formats::XmlElement> groups = root->find_child("Groups"))
	{
		for (const formats::XmlElement group : groups->get_children())
		{
			for (const formats::XmlElement parent : group.get_children()) factions.add_parent(get_attribute(group, "GroupName"), get_attribute(parent, "ParentName"));
		}
	}
	return factions;
}
} // namespace world
