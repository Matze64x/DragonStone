#pragma once

#include <cstdint>

#include "rpg/hero.hpp"
#include "rpg/random.hpp"
#include "rpg/skills.hpp"
#include "world/characters.hpp"
#include "world/item_data.hpp"

namespace rpg
{
enum class DamageKind : uint8_t
{
	Melee,
	Ranged,
	Magic
};

// What counts about somebody in a fight, with everything that is worn or known.
struct Fighter
{
	int level = 1;
	float max_health = 1.0f;
	Range melee_damage;
	Range ranged_damage;
	Range magic_damage;
	Armor armor;
	// in percent
	float critical_chance = 0.0f;
	// what a critical hit adds to the damage, on top of doubling it, in percent
	float critical_bonus = 0.0f;
	// of not being hit by a weapon in somebody's hand
	float evasion = 0.0f;
	// that whoever is hit from afar doesn't notice where it comes from
	float stealth = 0.0f;
};

Fighter make_fighter(const world::CombatValues& values);
// What a character would be like if it had this level, if that is higher than its own; it also gives more experience then.
world::CombatValues raise_level(world::CombatValues values, int level);
// with what the hero has learned, and what works at the moment
Fighter make_fighter(const Hero& hero, const world::ItemData& data, const world::SkillData& skills);
// how much of a blow the armor holds off, from 0 to 1
float get_protection(const Fighter& defender, DamageKind kind, int attacker_level);

struct Blow
{
	float damage = 0.0f;
	bool is_critical = false;
};
// One that hits. The strength is a factor for the damage of the attacker's weapon, and more damage comes on top of that.
Blow roll_blow(const Fighter& attacker, const Fighter& defender, DamageKind kind, float strength, Random& random, float extra_damage = 0.0f);
} // namespace rpg
