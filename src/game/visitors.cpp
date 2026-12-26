#include "game/visitors.hpp"

#include <algorithm>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace game
{
namespace
{
constexpr std::string_view mark = "guest/";

bool is_needed_at_home(const rpg::ItemStack& stack, const world::ItemData& data)
{
	const world::ItemPrototype* const prototype = data.find(stack.prototype);
	return prototype && (prototype->type == "QuestItem" || prototype->type == "Key");
}

// The function may change each of them, and returns whether it stays.
void change_items(rpg::Hero& hero, const std::function<bool(rpg::ItemStack&)>& function)
{
	const auto change = [&](std::vector<rpg::ItemStack>& stacks)
	{
		std::vector<rpg::ItemStack> kept;
		for (rpg::ItemStack& stack : stacks)
		{
			if (function(stack)) kept.push_back(std::move(stack));
		}
		stacks = std::move(kept);
	};
	std::vector<rpg::ItemStack> bag = hero.inventory.get_bag();
	change(bag);
	std::map<std::string, rpg::ItemStack> worn = hero.inventory.get_worn();
	std::erase_if(worn, [&](auto& entry) { return !function(entry.second); });
	hero.inventory = rpg::Inventory(std::move(bag), std::move(worn));
}

bool is_of_this_story(const rpg::ItemStack& stack)
{
	return !stack.name.empty() && !is_from_elsewhere(stack);
}
} // namespace

bool is_from_elsewhere(const rpg::ItemStack& stack)
{
	return stack.name.starts_with(mark);
}

rpg::Hero prepare_visit(rpg::Hero hero, const world::ItemData& data)
{
	const auto mark_item = [](rpg::ItemStack& stack)
	{
		if (is_of_this_story(stack)) stack.name.insert(0, mark);
	};
	change_items(hero, [&](rpg::ItemStack& stack)
	{
		mark_item(stack);
		return !is_needed_at_home(stack, data);
	});
	// they are named like those in the bag
	std::ranges::for_each(hero.other_weapons, mark_item);
	return hero;
}

rpg::Hero return_home(rpg::Hero hero, const rpg::Hero& home, const world::ItemData& data)
{
	const auto clean = [](rpg::ItemStack& stack) { stack.name = is_from_elsewhere(stack) ? stack.name.substr(mark.size()) : std::string(); };
	change_items(hero, [&](rpg::ItemStack& stack)
	{
		clean(stack);
		return !is_needed_at_home(stack, data);
	});
	std::ranges::for_each(hero.other_weapons, clean);
	for (const rpg::ItemStack& stack : home.inventory.get_bag())
	{
		if (is_needed_at_home(stack, data)) hero.inventory.add(stack, data);
	}
	return hero;
}

void hand_over(rpg::Hero& from, rpg::Hero& to)
{
	std::vector<rpg::ItemStack> bag = to.inventory.get_bag();
	change_items(from, [&](const rpg::ItemStack& stack)
	{
		if (!is_of_this_story(stack)) return true;
		// each of them exists only once
		const bool is_known = std::ranges::contains(bag, stack.name, &rpg::ItemStack::name) || std::ranges::any_of(to.inventory.get_worn(), [&](const auto& worn) { return worn.second.name == stack.name; });
		if (!is_known) bag.push_back(stack);
		return false;
	});
	to.inventory = rpg::Inventory(std::move(bag), to.inventory.get_worn());
}

void settle_items(rpg::Hero& saved, rpg::Hero& other)
{
	change_items(other, [&](const rpg::ItemStack& stack) { return !is_of_this_story(stack) || saved.inventory.remove_named(stack.name); });
}
} // namespace game
