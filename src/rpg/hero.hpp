#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "rpg/inventory.hpp"
#include "world/dragon_stats.hpp"
#include "world/item_data.hpp"

namespace rpg
{
constexpr int max_level = 60;

// what a player can raise
struct Stats
{
	int vitality = 0;
	int strength = 0;
	int dexterity = 0;
	int intelligence = 0;
	// for mana; the original calls it stamina or fatigue in its data
	int spirit = 0;
};

// something that has been drunk or eaten and still works
struct ActiveEffect
{
	// as in world::ItemEffect
	std::string type;
	float value = 0.0f;
	// all of it, and what is left
	float duration = 0.0f;
	float seconds = 0.0f;
	// of the skill that it comes from, for the player; may be empty
	std::string source;
};

// what everything that one wears adds; see world::ItemPrototype
struct Bonuses
{
	std::map<std::string, float> points;
	std::map<std::string, float> percents;
	// levels of skills
	std::map<std::string, int> skills;
	// what happens in fights, some of it only by chance
	std::vector<world::ItemEffect> effects;

	// the value with what is added to it
	float apply(const std::string& type, float value) const;
	float get_points(const std::string& type) const;
};

// A player's character.
// what a hero has chosen in the intro
enum class Path : uint8_t
{
	None,
	Wizard,
	Ranger,
	Warrior,
	// has begun somewhere else, or long ago
	Finished
};

struct Hero
{
	bool is_female = false;
	// the meshes for these; the usual ones if they are empty
	std::string head;
	std::string hair;
	// the bank with what the hero shouts; the usual one of the gender if it is empty
	std::string voice;
	int level = 1;
	int64_t experience = 0;
	int stat_points = 0;
	int skill_points = 0;
	// besides those for the levels
	int dragon_points = 0;
	int gold = 0;
	Stats stats;
	Path path = Path::None;
	float health = 0.0f;
	float mana = 0.0f;
	Inventory inventory;
	// their levels, by the name in lower case
	std::map<std::string, int> skills;
	// how many of these levels were gifts of the story instead of bought with points
	std::map<std::string, int> given_skills;
	// how far those can be learned that somebody has taught more about
	std::map<std::string, int> skill_caps;
	// What the number keys use: the name of a skill, or of an item with item_slot_start in front of it. Empty for nothing.
	std::array<std::string, 8> slots;
	// The weapons of the other set, as they are in the bag; and whether the second set is in the hands.
	std::vector<ItemStack> other_weapons;
	bool has_second_weapons = false;
	// the seconds until they can be used again
	std::map<std::string, float> cooldowns;
	// the limbs of the hero's creature, by the part of the body: "head", "body", "arms" and "legs"
	std::map<std::string, std::string> creature;
	// these aren't saved
	std::vector<ActiveEffect> effects;
	// only while the hero is a dragon; not saved either
	std::optional<world::DragonStats> dragon;
	// kept up to date by update_bonuses()
	Bonuses bonuses;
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

// Turns a hero into a dragon or back, or fits a dragon to the level. The same part of the health and mana stays.
void set_dragon(Hero& hero, std::optional<world::DragonStats> stats, const world::ItemData& data);
// after something has been put on or off; a dragon only has those of its armor
void update_bonuses(Hero& hero, const world::ItemData& data);
// with what works at the moment
Stats get_stats(const Hero& hero);
// Which part of the time burning, poison and bleeding don't last (Conditioned Body), and the same for stuns (Indomitable Will); from 0 to 1.
float get_body_resistance(const Hero& hero);
float get_will_resistance(const Hero& hero);
// Changes between the two sets of weapons. Those that aren't there anymore are left out.
void switch_weapons(Hero& hero, const world::ItemData& data);
int get_max_health(const Hero& hero);
int get_max_mana(const Hero& hero);
Range get_damage(const Hero& hero, const world::ItemData& data);
Range get_magic_damage(const Hero& hero, const world::ItemData& data);
Armor get_armor(const Hero& hero, const world::ItemData& data);

// Whether it can be used up by drinking or eating it. The same kind of effect doesn't add up, it begins again.
bool can_consume(const world::ItemPrototype& prototype);
void consume(Hero& hero, const world::ItemPrototype& prototype);
// as time goes by
void tick_effects(Hero& hero, float seconds);
// whether the item gives back health or mana
bool restores_health(const world::ItemPrototype& prototype);
bool restores_mana(const world::ItemPrototype& prototype);
// The one in the bag that is best now: the weakest that gives back all that is missing, or else the strongest. None if there is none or nothing is missing.
std::optional<std::size_t> find_health_item(const Hero& hero, const world::ItemData& data);
std::optional<std::size_t> find_mana_item(const Hero& hero, const world::ItemData& data);

// what an enemy of this level is worth
int get_kill_experience(int level);
// all that is needed to reach a level
int64_t get_needed_experience(int level);
// returns how many levels the hero has gained
int add_experience(Hero& hero, int64_t experience);
} // namespace rpg
