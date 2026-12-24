#pragma once

#include <map>
#include <optional>
#include <string>

#include "rpg/hero.hpp"
#include "world/characters.hpp"
#include "world/item_data.hpp"
#include "world/skills.hpp"

// the creature that a hero can put together from limbs
namespace rpg
{
// Of all parts, by the names of the items in lower case. Those that nobody has changed are the simplest ones.
std::map<std::string, std::string> get_limbs(const Hero& hero);
// Why the hero can't use this limb, for the player; nullopt if it is possible.
std::optional<std::string> find_limb_obstacle(const Hero& hero, const world::ItemData& data, const std::string& limb);
// Gives the creature a limb out of the bag. The old one goes into the bag.
bool attach_limb(Hero& hero, const world::ItemData& data, const std::string& limb);
// the creature as it is with its limbs, as strong as fits to the hero; it still needs a name and a place
world::Character make_creature(const Hero& hero, const world::ItemData& data, const world::SkillData& skills, world::Character prototype);
} // namespace rpg
