#include "rpg/crafting.hpp"

#include <algorithm>
#include <format>

#include "rpg/skills.hpp"

namespace rpg
{
bool has_ingredients(const Hero& hero, const world::Formula& formula)
{
	return std::ranges::all_of(formula.ingredients, [&](const world::Formula::Ingredient& ingredient) { return hero.inventory.count(ingredient.item) >= ingredient.amount; });
}

bool brew(Hero& hero, const world::ItemData& data, const std::string& formula)
{
	const auto found = data.formulas.find(formula);
	if (found == data.formulas.end() || found->second.potion.empty() || !has_ingredients(hero, found->second)) return false;
	for (const world::Formula::Ingredient& ingredient : found->second.ingredients) hero.inventory.remove(ingredient.item, ingredient.amount);
	hero.inventory.add({.prototype = found->second.potion, .name = {}, .amount = 1}, data);
	return true;
}

int get_enchantment_slots(const world::ItemPrototype& prototype)
{
	if (prototype.type != "Weapon" && prototype.type != "Armor" && prototype.type != "Equipment") return 0;
	// The original doesn't tell, except for a few items.
	constexpr int levels_per_slot = 12;
	constexpr int max_slots = 3;
	return std::max(std::min(1 + prototype.min_level / levels_per_slot, max_slots), int(prototype.enchantments.size()));
}

const ItemStack* find_stack(const Hero& hero, const std::string& slot, std::size_t number)
{
	if (slot.empty()) return number < hero.inventory.get_bag().size() ? &hero.inventory.get_bag()[number] : nullptr;
	const auto worn = hero.inventory.get_worn().find(slot);
	return worn == hero.inventory.get_worn().end() ? nullptr : &worn->second;
}

std::optional<std::string> find_enchanting_obstacle(const Hero& hero, const world::ItemData& data, const ItemStack& stack, const std::string& addition)
{
	const world::ItemPrototype* const prototype = data.find(stack.prototype);
	if (!prototype) return "Nothing can be added to this.";
	const world::ItemPrototype* const charm = data.find(addition);
	if (charm && charm->type == "Charm")
	{
		if (int(stack.charms.size()) >= prototype->charm_slots) return "There is no room for another charm.";
		return hero.inventory.count(addition) > 0 ? std::nullopt : std::optional<std::string>("You don't have this charm.");
	}
	const auto formula = data.formulas.find(addition);
	const auto enchantment = formula == data.formulas.end() ? data.enchantments.end() : data.enchantments.find(formula->second.enchantment);
	if (enchantment == data.enchantments.end()) return "This isn't an enchantment.";
	const world::ItemEffect& effect = enchantment->second;
	const std::string type = prototype->type == "Weapon" ? "weapon" : prototype->type == "Armor" ? "armor" : prototype->type == "Equipment" ? "jewelry" : "";
	if (type.empty() || effect.item_type != type) return "It doesn't fit to this.";
	if (hero.level < effect.min_level) return std::format("You have to be of level {}.", effect.min_level);
	for (const std::vector<std::string>* const names : {&prototype->enchantments, &stack.enchantments})
	{
		for (const std::string& name : *names)
		{
			const auto other = data.enchantments.find(name);
			if (other != data.enchantments.end() && other->second.type == effect.type) return std::format("It already has {}.", other->second.title);
		}
	}
	if (int(prototype->enchantments.size() + stack.enchantments.size()) >= get_enchantment_slots(*prototype)) return "It is fully enchanted.";
	return has_ingredients(hero, formula->second) ? std::nullopt : std::optional<std::string>("Some ingredients are missing.");
}

bool enchant(Hero& hero, const world::ItemData& data, const std::string& slot, std::size_t number, const std::string& addition)
{
	const ItemStack* const stack = find_stack(hero, slot, number);
	if (!stack || find_enchanting_obstacle(hero, data, *stack, addition)) return false;
	const auto formula = data.formulas.find(addition);
	// the item first, as the numbers in the bag change afterwards
	hero.inventory.change(slot, number, [&](ItemStack& changed)
	{
		if (formula == data.formulas.end()) changed.charms.push_back(addition);
		else changed.enchantments.push_back(formula->second.enchantment);
	});
	if (formula == data.formulas.end()) hero.inventory.remove(addition, 1);
	else
	{
		for (const world::Formula::Ingredient& ingredient : formula->second.ingredients) hero.inventory.remove(ingredient.item, ingredient.amount);
	}
	return true;
}

LessonResult can_take_lesson(const Hero& hero, const world::Lesson& lesson)
{
	if (get_skill_cap(hero, lesson.skill) >= lesson.max_level) return LessonResult::Known;
	if (hero.level < lesson.required_level) return LessonResult::LevelTooLow;
	return hero.gold >= lesson.gold ? LessonResult::Possible : LessonResult::NoGold;
}

bool take_lesson(Hero& hero, const world::Lesson& lesson)
{
	if (can_take_lesson(hero, lesson) != LessonResult::Possible) return false;
	hero.gold -= lesson.gold;
	hero.skill_caps[lesson.skill] = lesson.max_level;
	return true;
}
} // namespace rpg
