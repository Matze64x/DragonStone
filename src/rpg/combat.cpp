#include "rpg/combat.hpp"

#include <algorithm>
#include <cmath>
#include <string>

#include "rpg/equipment.hpp"

namespace rpg
{
namespace
{
// the original's for characters that no player controls, from rpgstats_formulas.xml
constexpr float base_health = 4.0f;
constexpr float health_per_level = 4.0f;
constexpr float health_per_vitality = 4.0f;
constexpr float damage_per_stat = 0.5f;
constexpr float max_protection = 0.66f;

// How the armor becomes a protection isn't in the data. With this, the usual armor of a level holds off about a fifth.
constexpr float armor_base = 10.0f;
constexpr float armor_per_level = 5.0f;

constexpr float hero_critical_chance = 5.0f;
constexpr float critical_factor = 2.0f;

Range add_bonus(Range damage, float stat)
{
	const int bonus = int(stat * damage_per_stat);
	return {.min = damage.min + bonus, .max = damage.max + bonus};
}

Range increase(Range damage, float percent, float points)
{
	const auto change = [&](int value) { return std::max(int(std::lround(float(value) * (1.0f + percent / 100.0f) + points)), 0); };
	return {.min = change(damage.min), .max = change(damage.max)};
}
} // namespace

Fighter make_fighter(const world::CombatValues& values)
{
	const float health = base_health + health_per_level * float(values.level) + health_per_vitality * values.vitality + values.extra_health;
	Fighter fighter{.level = std::max(values.level, 1), .max_health = std::max(health * (1.0f + values.extra_health_percent / 100.0f), 1.0f)};
	fighter.melee_damage = add_bonus({.min = values.min_melee_damage, .max = values.max_melee_damage}, values.strength);
	fighter.ranged_damage = add_bonus({.min = values.min_ranged_damage, .max = values.max_ranged_damage}, values.dexterity);
	fighter.magic_damage = add_bonus({.min = values.min_magic_damage, .max = values.max_magic_damage}, values.intelligence);
	fighter.armor = {.melee = values.melee_armor, .ranged = values.ranged_armor, .magic = values.magic_armor};
	fighter.critical_chance = values.critical_chance;
	return fighter;
}

world::CombatValues raise_level(world::CombatValues values, int level)
{
	const int before = values.level;
	// dummies for training have none
	if (before < 1 || level <= before) return values;
	values.level = level;
	// how the values of those in the levels grow, see docs/formats/encounters.md
	const float gained = float(level - before);
	for (float* const stat : {&values.vitality, &values.strength, &values.dexterity, &values.intelligence}) *stat += gained;
	constexpr float extra_health_per_level = 14.0f;
	values.extra_health += extra_health_per_level * gained;
	constexpr float first_damage = 4.0f;
	const float damage_factor = (float(level) + first_damage) / (float(before) + first_damage);
	for (int* const damage : {&values.min_melee_damage, &values.max_melee_damage, &values.min_ranged_damage, &values.max_ranged_damage, &values.min_magic_damage, &values.max_magic_damage}) *damage = int(std::lround(float(*damage) * damage_factor));
	const float armor_factor = float(level) / float(before);
	for (int* const armor : {&values.melee_armor, &values.ranged_armor, &values.magic_armor}) *armor = int(std::lround(float(*armor) * armor_factor));
	values.experience = int(std::lround(double(values.experience) * double(get_kill_experience(level)) / double(get_kill_experience(before))));
	return values;
}

Fighter make_fighter(const Hero& hero, const world::ItemData& data, const world::SkillData& skills)
{
	const Range damage = get_damage(hero, data);
	Fighter fighter{.level = hero.level, .max_health = float(get_max_health(hero)), .melee_damage = damage, .ranged_damage = damage, .magic_damage = get_magic_damage(hero, data), .armor = get_armor(hero, data), .critical_chance = hero_critical_chance + hero.bonuses.get_points("critchance")};
	fighter.critical_bonus = std::max(hero.bonuses.get_points("heightenedreflexesflatmods") + hero.bonuses.get_points("heightenedreflexespercentilemods"), 0.0f);
	const auto get = [&](const char* name, std::size_t parameter)
	{
		const world::Skill::Level* const level = find_skill_level(hero, skills, name);
		return level ? level->get(parameter) : 0.0f;
	};
	const std::string weapon = get_weapon_name(hero.inventory, data);
	const char* const expertise = weapon == "ua" ? "unarmed expertise" : weapon == "1h" ? "single handed weapon expertise" : weapon == "1hsh" ? "sword and shield expertise" : weapon == "2hsw" ? "two handed weapon expertise" : weapon == "dw" ? "dual wielding expertise" : "";
	fighter.melee_damage = increase(fighter.melee_damage, get(expertise, 1), 0.0f);
	if (weapon == "1hsh") fighter.armor.melee += int(float(fighter.armor.melee) * get(expertise, 2) / 100.0f);
	fighter.ranged_damage = increase(fighter.ranged_damage, get("ranger strength", 1), 0.0f);
	fighter.magic_damage = increase(fighter.magic_damage, 0.0f, get("destruction", 1));
	fighter.critical_chance += get("death blow", 1);
	fighter.evasion = get("evade", 1);
	fighter.stealth = get("ranger stealth", 1);
	for (const ActiveEffect& effect : hero.effects)
	{
		if (effect.type == "melee damage") fighter.melee_damage = increase(fighter.melee_damage, 0.0f, effect.value);
		else if (effect.type == "ranged damage") fighter.ranged_damage = increase(fighter.ranged_damage, 0.0f, effect.value);
		else if (effect.type == "magic damage") fighter.magic_damage = increase(fighter.magic_damage, 0.0f, effect.value);
		else if (effect.type == "melee armor") fighter.armor.melee += int(effect.value);
		else if (effect.type == "ranged armor") fighter.armor.ranged += int(effect.value);
		else if (effect.type == "magic armor") fighter.armor.magic += int(effect.value);
	}
	return fighter;
}

float get_protection(const Fighter& defender, DamageKind kind, int attacker_level)
{
	const int armor = kind == DamageKind::Melee ? defender.armor.melee : kind == DamageKind::Ranged ? defender.armor.ranged : defender.armor.magic;
	if (armor <= 0) return 0.0f;
	return std::min(float(armor) / (float(armor) + armor_base + armor_per_level * float(std::max(attacker_level, 1))), max_protection);
}

Blow roll_blow(const Fighter& attacker, const Fighter& defender, DamageKind kind, float strength, Random& random, float extra_damage)
{
	const Range range = kind == DamageKind::Melee ? attacker.melee_damage : kind == DamageKind::Ranged ? attacker.ranged_damage : attacker.magic_damage;
	Blow blow{.damage = float(random.next_int(range.min, range.max)) * strength + extra_damage};
	blow.is_critical = random.next_float() * 100.0f < attacker.critical_chance;
	if (blow.is_critical) blow.damage *= critical_factor + attacker.critical_bonus / 100.0f;
	// every blow counts at least a bit
	blow.damage = std::max(blow.damage * (1.0f - get_protection(defender, kind, attacker.level)), 1.0f);
	return blow;
}
} // namespace rpg
