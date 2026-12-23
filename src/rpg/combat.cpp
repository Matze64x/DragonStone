#include "rpg/combat.hpp"

#include <algorithm>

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

Fighter make_fighter(const Hero& hero, const world::ItemData& data)
{
	const Range damage = get_damage(hero, data);
	return {.level = hero.level, .max_health = float(get_max_health(hero)), .melee_damage = damage, .ranged_damage = damage, .magic_damage = get_magic_damage(hero, data), .armor = get_armor(hero, data), .critical_chance = hero_critical_chance};
}

float get_protection(const Fighter& defender, DamageKind kind, int attacker_level)
{
	const int armor = kind == DamageKind::Melee ? defender.armor.melee : kind == DamageKind::Ranged ? defender.armor.ranged : defender.armor.magic;
	if (armor <= 0) return 0.0f;
	return std::min(float(armor) / (float(armor) + armor_base + armor_per_level * float(std::max(attacker_level, 1))), max_protection);
}

Blow roll_blow(const Fighter& attacker, const Fighter& defender, DamageKind kind, float strength, Random& random)
{
	const Range range = kind == DamageKind::Melee ? attacker.melee_damage : kind == DamageKind::Ranged ? attacker.ranged_damage : attacker.magic_damage;
	Blow blow{.damage = float(random.next_int(range.min, range.max)) * strength};
	blow.is_critical = random.next_float() * 100.0f < attacker.critical_chance;
	if (blow.is_critical) blow.damage *= critical_factor;
	// every blow counts at least a bit
	blow.damage = std::max(blow.damage * (1.0f - get_protection(defender, kind, attacker.level)), 1.0f);
	return blow;
}
} // namespace rpg
