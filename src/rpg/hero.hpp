#pragma once

#include <cstdint>

#include "rpg/inventory.hpp"
#include "world/item_data.hpp"

namespace rpg
{
// what a player can raise
struct Stats
{
	int vitality = 1;
	int strength = 1;
	int dexterity = 1;
	int intelligence = 1;
	// for mana; the original calls it stamina or fatigue in its data
	int spirit = 1;
};

// A player's character.
struct Hero
{
	bool is_female = false;
	int level = 1;
	int64_t experience = 0;
	int stat_points = 0;
	int skill_points = 0;
	int gold = 0;
	Stats stats;
	float health = 0.0f;
	float mana = 0.0f;
	Inventory inventory;
};

struct Range
{
	int min = 0;
	int max = 0;
};

struct Armor
{
	int melee = 0;
	int ranged = 0;
	int magic = 0;
};

int get_max_health(const Hero& hero);
int get_max_mana(const Hero& hero);
Range get_damage(const Hero& hero, const world::ItemData& data);
Range get_magic_damage(const Hero& hero, const world::ItemData& data);
Armor get_armor(const Hero& hero, const world::ItemData& data);

// what an enemy of this level is worth
int get_kill_experience(int level);
// all that is needed to reach a level
int64_t get_needed_experience(int level);
// returns how many levels the hero has gained
int add_experience(Hero& hero, int64_t experience);
} // namespace rpg
