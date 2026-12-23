#include "rpg/hero.hpp"

#include <algorithm>
#include <cmath>

namespace rpg
{
namespace
{
// the original's, from rpgstats_formulas.xml
constexpr int base_health = 60;
constexpr int health_per_level = 4;
constexpr int health_per_vitality = 7;
constexpr int base_mana = 60;
constexpr int mana_per_level = 4;
constexpr int mana_per_spirit = 7;
constexpr float damage_per_stat = 0.5f;

// How many enemies of one's own level a level takes. The original doesn't tell; with what its quests give, this fits the levels of its regions.
constexpr int kills_per_level = 20;
constexpr int max_level = 60;
constexpr int stat_points_per_level = 4;
constexpr int skill_points_per_level = 1;

Range add_bonus(Range damage, int stat)
{
	// the first point is what everybody has
	const int bonus = int(std::lround(float(std::max(stat - 1, 0)) * damage_per_stat));
	return {.min = damage.min + bonus, .max = damage.max + bonus};
}
} // namespace

int get_max_health(const Hero& hero)
{
	return base_health + health_per_level * hero.level + health_per_vitality * hero.stats.vitality;
}

int get_max_mana(const Hero& hero)
{
	return base_mana + mana_per_level * hero.level + mana_per_spirit * hero.stats.spirit;
}

Range get_damage(const Hero& hero, const world::ItemData& data)
{
	// fists
	Range damage{.min = 1, .max = 2};
	bool has_weapon = false;
	bool is_bow = false;
	for (const auto& [slot, stack] : hero.inventory.get_worn())
	{
		const world::ItemPrototype* const prototype = data.find(stack.prototype);
		if (!prototype || prototype->max_damage <= 0) continue;
		if (!has_weapon) damage = {};
		has_weapon = true;
		is_bow = is_bow || prototype->sub_type == "WeaponBow";
		damage.min += prototype->min_damage;
		damage.max += prototype->max_damage;
	}
	return add_bonus(damage, is_bow ? hero.stats.dexterity : hero.stats.strength);
}

Range get_magic_damage(const Hero& hero, const world::ItemData& data)
{
	Range damage;
	for (const auto& [slot, stack] : hero.inventory.get_worn())
	{
		const world::ItemPrototype* const prototype = data.find(stack.prototype);
		if (!prototype) continue;
		damage.min += prototype->min_magic_damage;
		damage.max += prototype->max_magic_damage;
	}
	return add_bonus(damage, hero.stats.intelligence);
}

Armor get_armor(const Hero& hero, const world::ItemData& data)
{
	Armor armor;
	for (const auto& [slot, stack] : hero.inventory.get_worn())
	{
		const world::ItemPrototype* const prototype = data.find(stack.prototype);
		if (!prototype) continue;
		armor.melee += prototype->melee_armor;
		armor.ranged += prototype->ranged_armor;
		armor.magic += prototype->magic_armor;
	}
	return armor;
}

int get_kill_experience(int level)
{
	// close to what the original's characters have, for all levels
	return 2 * level * level + 7 * level + 4;
}

int64_t get_needed_experience(int level)
{
	int64_t sum = 0;
	for (int i = 1; i < level; i++) sum += int64_t(kills_per_level) * get_kill_experience(i);
	return sum;
}

int add_experience(Hero& hero, int64_t experience)
{
	hero.experience += std::max<int64_t>(experience, 0);
	int gained = 0;
	while (hero.level < max_level && hero.experience >= get_needed_experience(hero.level + 1))
	{
		hero.level++;
		hero.stat_points += stat_points_per_level;
		hero.skill_points += skill_points_per_level;
		gained++;
	}
	if (gained > 0)
	{
		hero.health = float(get_max_health(hero));
		hero.mana = float(get_max_mana(hero));
	}
	return gained;
}
} // namespace rpg
