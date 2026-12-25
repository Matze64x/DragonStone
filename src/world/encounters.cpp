#include "world/encounters.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <string_view>
#include <utility>

#include "formats/text.hpp"
#include "formats/xml_document.hpp"
#include "world/xml_values.hpp"

namespace world
{
namespace
{
float read_percent(const formats::XmlElement& source, std::string_view name, float otherwise)
{
	std::string_view text = source.find_attribute(name).value_or("");
	if (text.ends_with('%')) text.remove_suffix(1);
	return text.empty() ? otherwise : parse_float(text);
}

EncounterMember read_member(const formats::XmlElement& source)
{
	constexpr float max_count = 20.0f;
	constexpr float max_level = 100.0f;
	const auto get_number = [&](std::string_view name, float otherwise)
	{
		const std::string_view text = source.find_attribute(name).value_or("");
		return text.empty() ? otherwise : parse_float(text);
	};
	EncounterMember member{.prototype = "arch_" + formats::to_lower(source.find_attribute("ArchType").value_or("")), .title = std::string(source.find_attribute("Name").value_or("")), .script = std::string(source.find_attribute("LuaScript").value_or(""))};
	member.count = int(std::clamp(get_number("Amount", 1.0f), 0.0f, max_count));
	member.level = int(std::clamp(get_number("Level", 1.0f), 1.0f, max_level));
	member.experience = std::clamp(get_number("XPMod", 1.0f), 0.0f, 100.0f);
	member.damage = std::clamp(read_percent(source, "DamageMod", 100.0f), 0.0f, 1000.0f) / 100.0f;
	member.health = std::clamp(read_percent(source, "HPMod", 100.0f), 1.0f, 10000.0f) / 100.0f;
	member.melee_protection = std::clamp(read_percent(source, "MeleeMod", 0.0f), -100.0f, 100.0f);
	member.ranged_protection = std::clamp(read_percent(source, "RangedMod", 0.0f), -100.0f, 100.0f);
	member.magic_protection = std::clamp(read_percent(source, "MagicMod", 0.0f), -100.0f, 100.0f);
	member.returns = source.find_attribute("Respawns").value_or("0") != "0";
	return member;
}
} // namespace

std::unordered_map<std::string, std::vector<Encounter>> load_encounters(const formats::GameFiles& files, Episode episode)
{
	std::unordered_map<std::string, std::vector<Encounter>> zones;
	const std::optional<formats::XmlDocument> document = read_xml(files, get_episode_directory(episode) + "/rpgstats_encounters.xml");
	const std::optional<formats::XmlElement> list = document ? document->get_root().find_child("Areas") : std::nullopt;
	if (!list) return zones;
	for (const formats::XmlElement zone : list->get_children())
	{
		std::vector<Encounter>& encounters = zones[formats::to_lower(zone.find_attribute("ID").value_or(""))];
		for (const formats::XmlElement source : zone.get_children())
		{
			const std::string_view frequency = source.find_attribute("Freq").value_or("");
			Encounter encounter{.frequency = frequency.empty() ? 1.0f : std::max(parse_float(frequency), 0.0f)};
			for (const formats::XmlElement member : source.get_children()) encounter.members.push_back(read_member(member));
			if (!encounter.members.empty()) encounters.push_back(std::move(encounter));
		}
	}
	return zones;
}

Character make_encounter_character(const Character& prototype, const EncounterMember& member)
{
	Character character = prototype;
	if (!member.title.empty()) character.title = member.title;
	if (!member.script.empty()) character.script = member.script;
	CombatValues& combat = character.combat;
	const float level = float(member.level);
	combat.level = member.level;
	// what the enemies that stand in the levels have as well
	combat.vitality = combat.strength = combat.dexterity = combat.intelligence = level;
	constexpr float extra_health_per_level = 14.0f;
	combat.extra_health = extra_health_per_level * level;
	combat.extra_health_percent = (member.health - 1.0f) * 100.0f;
	const int max_damage = int(std::lround((level + 4.0f) * member.damage));
	const int min_damage = int(std::lround((level + 4.0f) * 0.6f * member.damage));
	combat.min_melee_damage = combat.min_ranged_damage = combat.min_magic_damage = min_damage;
	combat.max_melee_damage = combat.max_ranged_damage = combat.max_magic_damage = max_damage;
	// half of the level is usual, all of it is much
	const auto get_armor = [&](float percent) { return int(std::lround(std::max(level * (0.5f + percent / 100.0f), 0.0f))); };
	combat.melee_armor = get_armor(member.melee_protection);
	combat.ranged_armor = get_armor(member.ranged_protection);
	combat.magic_armor = get_armor(member.magic_protection);
	combat.experience = int(std::lround((1.8f * level * level + 9.5f * level) * member.experience));
	return character;
}
} // namespace world
