#include "rpg/inventory.hpp"

#include <algorithm>
#include <utility>

#include "formats/text.hpp"

namespace rpg
{
namespace
{
constexpr const char* left_hand = "handL";
constexpr const char* right_hand = "handR";

// bows are held in the left hand, large swords in the right one, but both need the other one as well
bool needs_both_hands(const world::ItemPrototype& prototype)
{
	return prototype.sub_type == "WeaponBow" || prototype.sub_type.ends_with("2H");
}
} // namespace

void Inventory::add(ItemStack stack, const world::ItemData& data)
{
	if (stack.amount <= 0) return;
	const world::ItemPrototype* const prototype = data.find(stack.prototype);
	const bool can_join = stack.name.empty() && (!prototype || prototype->slots.empty());
	const auto same = std::ranges::find_if(bag, [&](const ItemStack& other) { return other.name.empty() && other.prototype == stack.prototype; });
	if (can_join && same != bag.end()) same->amount += stack.amount;
	else bag.push_back(std::move(stack));
}

int Inventory::remove(std::string_view prototype, int amount)
{
	const std::string wanted = formats::to_lower(prototype);
	int left = amount;
	for (ItemStack& stack : bag)
	{
		if (stack.prototype != wanted) continue;
		const int taken = std::min(left, stack.amount);
		stack.amount -= taken;
		left -= taken;
	}
	std::erase_if(bag, [](const ItemStack& stack) { return stack.amount <= 0; });
	for (auto entry = worn.begin(); entry != worn.end() && left > 0;)
	{
		if (entry->second.prototype != wanted)
		{
			++entry;
			continue;
		}
		entry = worn.erase(entry);
		left--;
	}
	return amount - left;
}

bool Inventory::remove_named(std::string_view name)
{
	const std::string wanted = formats::to_lower(name);
	if (wanted.empty()) return false;
	return std::erase_if(bag, [&](const ItemStack& stack) { return stack.name == wanted; }) + std::erase_if(worn, [&](const auto& entry) { return entry.second.name == wanted; }) > 0;
}

int Inventory::count(std::string_view prototype) const
{
	const std::string wanted = formats::to_lower(prototype);
	int amount = 0;
	for (const ItemStack& stack : bag) amount += stack.prototype == wanted ? stack.amount : 0;
	for (const auto& [slot, stack] : worn) amount += stack.prototype == wanted ? stack.amount : 0;
	return amount;
}

void Inventory::change(const std::string& slot, std::size_t number, const std::function<void(ItemStack&)>& function)
{
	function(slot.empty() ? bag.at(number) : worn.at(slot));
}

ItemStack Inventory::take(std::size_t index)
{
	ItemStack stack = std::move(bag.at(index));
	bag.erase(bag.begin() + std::ptrdiff_t(index));
	return stack;
}

bool Inventory::wear(std::size_t index, const world::ItemData& data)
{
	const world::ItemPrototype* const prototype = index < bag.size() ? data.find(bag[index].prototype) : nullptr;
	if (!prototype || prototype->slots.empty()) return false;
	const ItemStack stack = take(index);
	// one of two rings or hands that is free, or else the first; weapons go into the right hand
	std::string slot = prototype->slots.front();
	if (std::ranges::contains(prototype->slots, right_hand) && !worn.contains(right_hand)) slot = right_hand;
	else if (const auto free = std::ranges::find_if(prototype->slots, [&](const std::string& candidate) { return !worn.contains(candidate); }); free != prototype->slots.end()) slot = *free;
	else if (std::ranges::contains(prototype->slots, right_hand)) slot = right_hand;
	if (prototype->type == "DragonArmor") slot = std::string(dragon_slot_start) + slot;
	take_off(slot, data);
	if (slot == left_hand || slot == right_hand)
	{
		const std::string other_slot = slot == left_hand ? right_hand : left_hand;
		const auto other = worn.find(other_slot);
		const world::ItemPrototype* const other_prototype = other == worn.end() ? nullptr : data.find(other->second.prototype);
		if (needs_both_hands(*prototype) || (other_prototype && needs_both_hands(*other_prototype))) take_off(other_slot, data);
	}
	worn[slot] = stack;
	return true;
}

void Inventory::take_off(const std::string& slot, const world::ItemData& data)
{
	const auto entry = worn.find(slot);
	if (entry == worn.end()) return;
	ItemStack stack = std::move(entry->second);
	worn.erase(entry);
	add(std::move(stack), data);
}
} // namespace rpg
