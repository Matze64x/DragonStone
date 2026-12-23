#pragma once

#include <cstdint>

#include "rpg/hero.hpp"
#include "rpg/random.hpp"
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
};

Fighter make_fighter(const world::CombatValues& values);
// a weapon only gives the damage of its kind
Fighter make_fighter(const Hero& hero, const world::ItemData& data);
// how much of a blow the armor holds off, from 0 to 1
float get_protection(const Fighter& defender, DamageKind kind, int attacker_level);

struct Blow
{
	float damage = 0.0f;
	bool is_critical = false;
};
// one that hits; the strength is a factor for the damage
Blow roll_blow(const Fighter& attacker, const Fighter& defender, DamageKind kind, float strength, Random& random);
} // namespace rpg
