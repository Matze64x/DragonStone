#include "rpg/treasure.hpp"

#include <algorithm>
#include <string>

#include "formats/text.hpp"

namespace rpg
{
namespace
{
constexpr const char* gold_prototype = "it_gold";

// one that fits the level, or else any
const std::string* choose_item(const world::ItemData& data, const std::vector<std::string>& group, int level, Random& random)
{
	std::vector<const std::string*> fitting;
	for (const std::string& name : group)
	{
		const world::ItemPrototype* const prototype = data.find(name);
		if (prototype && prototype->min_level <= level && level <= prototype->max_level) fitting.push_back(&name);
	}
	if (!fitting.empty()) return fitting[std::size_t(random.next_int(0, int(fitting.size()) - 1))];
	return group.empty() ? nullptr : &group[std::size_t(random.next_int(0, int(group.size()) - 1))];
}

void add_from(const world::ItemData& data, const std::string& group_name, int amount, int level, Random& random, std::vector<ItemStack>& found)
{
	// about what one gets for an enemy of this level
	const int gold = random.next_int(2 + level * 2, 6 + level * 5);
	const auto group = data.groups.find(group_name);
	const std::string* const item = group == data.groups.end() ? &group_name : choose_item(data, group->second, level, random);
	if (!item || !data.find(*item)) return;
	const int total = *item == gold_prototype ? gold * amount : amount;
	const auto same = std::ranges::find(found, *item, &ItemStack::prototype);
	if (same != found.end() && data.find(*item)->slots.empty()) same->amount += total;
	else found.push_back({.prototype = *item, .name = {}, .amount = total});
}
} // namespace

std::vector<ItemStack> roll_treasure(const world::ItemData& data, std::string_view name, int level, Random& random)
{
	std::vector<ItemStack> found;
	const auto treasure = data.treasures.find(formats::to_lower(name));
	if (treasure == data.treasures.end()) return found;
	int total = 0;
	for (const world::Treasure::Entry& entry : treasure->second.entries)
	{
		if (entry.frequency < 0) add_from(data, entry.group, -entry.frequency, level, random, found);
		else total += entry.frequency;
	}
	if (total <= 0) return found;
	const int count = random.next_int(treasure->second.min_amount, treasure->second.max_amount);
	for (int i = 0; i < count; i++)
	{
		int number = random.next_int(0, total - 1);
		for (const world::Treasure::Entry& entry : treasure->second.entries)
		{
			if (entry.frequency <= 0) continue;
			number -= entry.frequency;
			if (number >= 0) continue;
			// "dummy" has no group and no item
			add_from(data, entry.group, 1, level, random, found);
			break;
		}
	}
	return found;
}
} // namespace rpg
