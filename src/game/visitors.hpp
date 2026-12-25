#pragma once

#include "rpg/hero.hpp"
#include "rpg/inventory.hpp"
#include "world/item_data.hpp"

// What happens to the items of heroes who play in the story of somebody else. Each story knows certain items by their names, and those of one must not be taken for those of another.
namespace game
{
// one that the hero's own story knows
bool is_from_elsewhere(const rpg::ItemStack& stack);
// The hero as it goes to another story: what its own one needs stays at home, and the other certain items are marked.
rpg::Hero prepare_visit(rpg::Hero hero, const world::ItemData& data);
// The hero as it comes back, with what it had left at home. Of the other story's certain items, it keeps copies that nobody needs.
rpg::Hero return_home(rpg::Hero hero, const rpg::Hero& home, const world::ItemData& data);
// the certain items of the story where they are, from somebody who leaves to somebody who stays
void hand_over(rpg::Hero& from, rpg::Hero& to);
// After an older saved game was loaded, whose hero has everything that the group had then: the others keep what they carry of it, and lose what hasn't been found yet.
void settle_items(rpg::Hero& saved, rpg::Hero& other);
} // namespace game
