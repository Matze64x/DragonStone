#pragma once

#include <cstddef>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "world/item_data.hpp"

namespace rpg
{
// Armor for dragons is worn besides everything else, in slots with this in front of their names.
constexpr std::string_view dragon_slot_start = "dragon ";
inline bool is_dragon_slot(std::string_view slot) { return slot.starts_with(dragon_slot_start); }

// some items of the same kind
struct ItemStack
{
	// in lower case
	std::string prototype;
	// Of a certain item that the story knows, in lower case. Empty for all others.
	std::string name;
	int amount = 1;
	// what has been added to it, by the names in lower case; and items that were put into it
	std::vector<std::string> enchantments;
	std::vector<std::string> charms;
};

// what somebody carries and wears
class Inventory
{
public:
	Inventory() = default;
	// what was saved
	Inventory(std::vector<ItemStack> bag, std::map<std::string, ItemStack> worn) : bag(std::move(bag)), worn(std::move(worn)) {}

	// puts it to others of its kind, unless it is something to wear or has a name
	void add(ItemStack stack, const world::ItemData& data);
	// Takes away so many of a kind, wherever they are. Returns how many there were, at most the amount.
	int remove(std::string_view prototype, int amount);
	// returns whether it was there
	bool remove_named(std::string_view name);
	int count(std::string_view prototype) const;

	// Puts on what is in the bag. What was there before, or can't be used at the same time, goes back into the bag. Returns whether one can wear it.
	bool wear(std::size_t index, const world::ItemData& data);
	void take_off(const std::string& slot, const world::ItemData& data);

	const std::vector<ItemStack>& get_bag() const { return bag; }
	// by slot, such as "torso"
	const std::map<std::string, ItemStack>& get_worn() const { return worn; }
	// takes it out of the bag; the index has to be valid
	ItemStack take(std::size_t index);
	// Changes what is worn in a slot, or has this number in the bag if the slot is empty. It has to exist.
	void change(const std::string& slot, std::size_t number, const std::function<void(ItemStack&)>& function);

private:
	std::vector<ItemStack> bag;
	std::map<std::string, ItemStack> worn;
};
} // namespace rpg
