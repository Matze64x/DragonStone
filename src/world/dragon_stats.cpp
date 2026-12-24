#include "world/dragon_stats.hpp"

#include <algorithm>
#include <optional>
#include <string_view>

#include "world/xml_values.hpp"

namespace world
{
std::vector<DragonStats> load_dragon_stats(const formats::GameFiles& files, Episode episode)
{
	std::vector<DragonStats> all;
	const std::optional<formats::XmlDocument> document = read_xml(files, get_episode_directory(episode) + "/rpgstats_dragonstats.xml");
	const std::optional<formats::XmlElement> list = document ? document->get_root().find_child("DragonStats") : std::nullopt;
	if (!list) return all;
	for (const formats::XmlElement source : list->get_children())
	{
		const auto get = [&](std::string_view name)
		{
			const std::optional<formats::XmlElement> child = source.find_child(name);
			return child && !child->get_text().empty() ? parse_float(child->get_text()) : 0.0f;
		};
		all.push_back({.level = int(get("DragonLevel")), .vitality = int(get("Vitality")), .spirit = int(get("Stamina")), .mana_regeneration = get("ManaRegen"), .offence = get("Offence"), .defence = get("Defence")});
	}
	std::ranges::sort(all, {}, &DragonStats::level);
	return all;
}
} // namespace world
