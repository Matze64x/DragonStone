#pragma once

#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "formats/game_files.hpp"
#include "world/episode.hpp"

namespace world
{
// what it does to whoever drinks or eats it
struct ItemEffect
{
	// in lower case, such as "healing" or "strength"; src/rpg knows what they mean
	std::string type;
	float value = 0.0f;
	int seconds = 0;
	// for the player
	std::string description;
	// in percent, for those that don't always work
	float chance = 100.0f;
	std::string title;
	// What can have it, in lower case: "weapon", "armor", "jewelry", "potions" or "consumable". The hero has to be of that level.
	std::string item_type;
	int min_level = 0;
};

// How something is made. All names are in lower case.
struct Formula
{
	struct Ingredient
	{
		std::string item;
		int amount = 1;
	};

	// among the enchantments
	std::string enchantment;
	std::vector<Ingredient> ingredients;
	// what comes out of it; empty if it is for enchanting something
	std::string potion;
};

// what somebody teaches: how far one can learn a skill
struct Lesson
{
	std::string skill;
	int max_level = 0;
	int gold = 0;
	int required_level = 0;
	// others have to be made possible by the story
	bool is_available = false;
};

// a kind of item
struct ItemPrototype
{
	// what changes a value of whoever wears it
	struct Modifier
	{
		// in lower case, such as "strength" or "hpflatmods"
		std::string type;
		float value = 0.0f;
		// a part of what there is instead of points
		bool is_percent = false;
	};
	struct SkillBoost
	{
		// in lower case
		std::string skill;
		int levels = 0;
	};

	std::string name;
	// such as "Door", "Weapon" or "Consumable", and "WeaponSword1H"
	std::string type;
	std::string sub_type;
	// for the player; may be empty
	std::string title;
	std::string description;
	// in a level; empty if it can't be seen
	std::string model_file;
	// on a character, without "M_" for men or "F_" for women if it has one; empty if it can't be seen
	std::string mesh;
	// the picture for windows, among the textures
	std::string icon;
	// what the names of its sounds begin with
	std::string sound_tag;
	// where one can wear it, such as "torso", "handL" and "handR"
	std::vector<std::string> slots;
	bool can_pick_up = false;
	bool can_be_used = false;
	bool can_walk_through = false;
	int gold = 0;
	int min_level = 0;
	int max_level = 0;
	int min_damage = 0;
	int max_damage = 0;
	int min_magic_damage = 0;
	int max_magic_damage = 0;
	int melee_armor = 0;
	int ranged_armor = 0;
	int magic_armor = 0;
	// what one can read in it, see load_book(); may be empty
	std::string book;
	// only of what is used up that way
	std::vector<ItemEffect> effects;
	std::vector<Modifier> modifiers;
	std::vector<SkillBoost> skill_boosts;
	// that it always has, by their names in lower case
	std::vector<std::string> enchantments;
	int charm_slots = 0;
	// of limbs: the script and skills that a creature has with them, such as "script=creature_mage.lua skill1=... skilllevel1=2"
	std::string parameters;
	// what is in it: the names of a treasure and an inventory; may be empty
	std::string treasure;
	std::string inventory;
};

// what somebody has at the beginning
struct InventoryEntry
{
	std::string prototype;
	int amount = 1;
	bool is_worn = false;
};

// something that is found by chance
struct Treasure
{
	struct Entry
	{
		// of items, or a single one; "DUMMY" is nothing
		std::string group;
		// how likely it is, compared with the others; if it is negative, so many are always there
		int frequency = 0;
	};

	int min_amount = 1;
	int max_amount = 1;
	std::vector<Entry> entries;
};

struct Reward
{
	struct Part
	{
		// one of these
		std::string item;
		std::string treasure;
		int amount = 1;
		int gold = 0;
		int experience = 0;
	};

	// one always gets these
	std::vector<Part> parts;
	// and may choose so many of those
	int choice_count = 0;
	std::vector<Part> choices;
};

// What is known about all items of an episode. All names are in lower case.
struct ItemData
{
	std::unordered_map<std::string, ItemPrototype> prototypes;
	std::unordered_map<std::string, std::vector<InventoryEntry>> inventories;
	std::unordered_map<std::string, Treasure> treasures;
	std::unordered_map<std::string, std::vector<std::string>> groups;
	std::unordered_map<std::string, Reward> rewards;
	std::unordered_map<std::string, ItemEffect> enchantments;
	// by the item that explains them
	std::unordered_map<std::string, Formula> formulas;
	// by the name of the list, from the lowest to the highest level of each skill
	std::unordered_map<std::string, std::vector<Lesson>> lessons;

	// ignores the case; nullptr if there is none
	const ItemPrototype* find(std::string_view name) const;
};

std::unordered_map<std::string, ItemPrototype> load_item_prototypes(const formats::GameFiles& files, Episode episode);
ItemData load_item_data(const formats::GameFiles& files, Episode episode);
// The texts of its pages; empty if there is no such book.
std::vector<std::string> load_book(const formats::GameFiles& files, std::string_view name);
} // namespace world
