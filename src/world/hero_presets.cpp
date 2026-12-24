#include "world/hero_presets.hpp"

#include <algorithm>
#include <optional>

#include "world/xml_values.hpp"

namespace world
{
std::vector<HeroPreset> load_hero_presets(const formats::GameFiles& files)
{
	std::vector<HeroPreset> presets;
	const std::optional<formats::XmlDocument> document = read_xml(files, "CharacterCreatePresetData.xml");
	const std::optional<formats::XmlElement> root = document ? document->get_root().find_child("presets") : std::nullopt;
	const std::optional<formats::XmlElement> stats = root ? root->find_child("stats") : std::nullopt;
	if (!stats) return presets;
	for (const formats::XmlElement entry : stats->get_children())
	{
		const auto get = [&](const char* name) { return int(parse_float(get_attribute(entry, name))); };
		presets.push_back({.name = std::string(get_attribute(entry, "name")), .vitality = get("vitality"), .strength = get("strength"), .dexterity = get("dexterity"), .intelligence = get("intelligence"), .spirit = get("spirit"), .skills = {}});
	}
	const std::optional<formats::XmlElement> skills = root->find_child("skills");
	if (!skills) return presets;
	for (const formats::XmlElement entry : skills->get_children())
	{
		const auto preset = std::ranges::find(presets, get_attribute(entry, "name"), &HeroPreset::name);
		if (preset == presets.end()) continue;
		for (const formats::XmlElement skill : entry.get_children()) preset->skills.emplace_back(get_attribute(skill, "name"), int(parse_float(get_attribute(skill, "level"))));
	}
	return presets;
}
} // namespace world
