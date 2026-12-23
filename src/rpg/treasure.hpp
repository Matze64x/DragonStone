#pragma once

#include <string_view>
#include <vector>

#include "rpg/inventory.hpp"
#include "rpg/random.hpp"
#include "world/item_data.hpp"

namespace rpg
{
// What is found in a treasure by somebody of this level. The kind of gold is "it_gold". Empty if there is no such treasure.
std::vector<ItemStack> roll_treasure(const world::ItemData& data, std::string_view name, int level, Random& random);
} // namespace rpg
