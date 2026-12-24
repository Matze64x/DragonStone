#include "rpg/creature.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <format>
#include <string_view>
#include <utility>

namespace rpg
{
namespace
{
// the parts, and what the simplest items for them are called
constexpr std::array<std::pair<const char*, const char*>, 4> parts{{{"head", "it_limb_necromancer_head_1"}, {"body", "it_limb_necromancer_torso_1"}, {"arms", "it_limb_necromancer_arms_1"}, {"legs", "it_limb_necromancer_legs_1"}}};

// one of the values in a text such as "script=a.lua class=mage"
std::string_view find_parameter(std::string_view text, std::string_view name)
{
	while (!text.empty())
	{
		const std::size_t end = std::min(text.find(' '), text.size());
		const std::string_view entry = text.substr(0, end);
		if (entry.starts_with(name) && entry.size() > name.size() && entry[name.size()] == '=') return entry.substr(name.size() + 1);
		text.remove_prefix(std::min(end + 1, text.size()));
	}
	return {};
}

world::SkillPower make_power(std::string_view name, int level, const world::Skill::Level& values)
{
	world::SkillPower power{.level = level};
	// the descriptions in the game's files tell what the parameters are
	if (name == "creature_rushattack")
	{
		power.is_blow = true;
		power.strength = values.get(1);
		power.stun_chance = values.get(2);
	}
	else if (name == "creature_fatality")
	{
		power.is_blow = true;
		power.strength = 1.0f;
		power.deadly_part = values.get(1) / 100.0f;
	}
	else if (name == "creature_fireball")
	{
		power.damage = values.get(3);
		power.radius = values.get(5);
	}
	// several small ones, which fly as a single one here
	else power.damage = values.get(1) * values.get(2);
	return power;
}
} // namespace

std::map<std::string, std::string> get_limbs(const Hero& hero)
{
	std::map<std::string, std::string> limbs = hero.creature;
	for (const auto& [part, item] : parts) limbs.try_emplace(part, item);
	return limbs;
}

std::optional<std::string> find_limb_obstacle(const Hero& hero, const world::ItemData& data, const std::string& limb)
{
	const world::ItemPrototype* const prototype = data.find(limb);
	if (!prototype || prototype->type != "Limb" || prototype->slots.empty()) return "This isn't a limb.";
	if (hero.inventory.count(limb) == 0) return "You don't have it.";
	if (hero.level < prototype->min_level) return std::format("You have to be of level {}.", prototype->min_level);
	return std::nullopt;
}

bool attach_limb(Hero& hero, const world::ItemData& data, const std::string& limb)
{
	if (find_limb_obstacle(hero, data, limb)) return false;
	const std::string& part = data.find(limb)->slots.front();
	const std::map<std::string, std::string> limbs = get_limbs(hero);
	const auto old = limbs.find(part);
	if (old == limbs.end()) return false;
	const std::string old_limb = old->second;
	hero.inventory.remove(limb, 1);
	hero.inventory.add({.prototype = old_limb, .name = {}, .amount = 1}, data);
	hero.creature[part] = limb;
	return true;
}

world::Character make_creature(const Hero& hero, const world::ItemData& data, const world::SkillData& skills, world::Character creature)
{
	// The original doesn't tell the damage. This is about that of enemies of the same level.
	constexpr float min_damage = 1.4f;
	constexpr float max_damage = 2.3f;
	const float level = float(hero.level);
	std::map<std::string, float> bonuses;
	for (const auto& [part, item] : get_limbs(hero))
	{
		const world::ItemPrototype* const limb = data.find(item);
		if (!limb) continue;
		for (const world::ItemPrototype::Modifier& modifier : limb->modifiers) bonuses[modifier.type] += modifier.value;
		if (!limb->mesh.empty()) creature.held_weapons[part] = limb->mesh;
		// only the head thinks
		if (const std::string_view script = find_parameter(limb->parameters, "script"); !script.empty()) creature.script = script;
		for (int i = 1; i <= 2; i++)
		{
			const std::string name(find_parameter(limb->parameters, std::format("skill{}", i)));
			const std::string_view text = find_parameter(limb->parameters, std::format("skilllevel{}", i));
			int skill_level = 1;
			std::from_chars(text.data(), text.data() + text.size(), skill_level);
			const world::Skill* const skill = name.empty() ? nullptr : skills.find(name);
			if (!skill || skill->levels.empty()) continue;
			skill_level = std::clamp(skill_level, 1, int(skill->levels.size()));
			creature.skill_powers.emplace_back(name, make_power(name, skill_level, skill->levels[std::size_t(skill_level - 1)]));
		}
	}
	creature.stowed_weapons = creature.held_weapons;
	const auto increase = [&](const char* type, float value) { return int(std::lround(value * (1.0f + bonuses[type] / 100.0f))); };
	world::CombatValues& combat = creature.combat;
	combat.level = hero.level;
	combat.vitality = level;
	combat.extra_health_percent = bonuses["hppercentilemods"];
	combat.min_melee_damage = increase("meleedamagepercentilemods", level * min_damage + 1.0f);
	combat.max_melee_damage = increase("meleedamagepercentilemods", level * max_damage + 2.0f);
	combat.min_ranged_damage = combat.min_melee_damage;
	combat.max_ranged_damage = combat.max_melee_damage;
	combat.min_magic_damage = increase("magicdamagepercentilemods", level * min_damage + 1.0f);
	combat.max_magic_damage = increase("magicdamagepercentilemods", level * max_damage + 2.0f);
	combat.melee_armor += int(bonuses["meleeresistanceflatmods"]);
	combat.ranged_armor += int(bonuses["rangedresistanceflatmods"]);
	combat.magic_armor += int(bonuses["magicresistanceflatmods"]);
	combat.strikes_standing = combat.strikes_running = true;
	return creature;
}
} // namespace rpg
