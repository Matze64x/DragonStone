#pragma once

#include <optional>
#include <string>

#include "rpg/hero.hpp"
#include "world/item_data.hpp"

// brewing potions, enchanting things and learning more about skills
namespace rpg
{
// whether everything that it needs is there
bool has_ingredients(const Hero& hero, const world::Formula& formula);
// Uses up the ingredients and adds the potion. Returns whether it was possible.
bool brew(Hero& hero, const world::ItemData& data, const std::string& formula);

// how many enchantments fit into something, the ones that it always has included
int get_enchantment_slots(const world::ItemPrototype& prototype);
// What the hero wears in a slot, or has in the bag if the slot is empty; null if there is nothing.
const ItemStack* find_stack(const Hero& hero, const std::string& slot, std::size_t number);
// Why this can't be added to it, for the player; nullopt if it can. The addition is a formula, or a charm that is put into it.
std::optional<std::string> find_enchanting_obstacle(const Hero& hero, const world::ItemData& data, const ItemStack& stack, const std::string& addition);
// The slot and number are those of find_stack().
bool enchant(Hero& hero, const world::ItemData& data, const std::string& slot, std::size_t number, const std::string& addition);

enum class LessonResult
{
	Possible,
	// the hero knows at least as much
	Known,
	LevelTooLow,
	NoGold
};
LessonResult can_take_lesson(const Hero& hero, const world::Lesson& lesson);
bool take_lesson(Hero& hero, const world::Lesson& lesson);
} // namespace rpg
