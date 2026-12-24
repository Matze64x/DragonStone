#pragma once

#include <map>
#include <string>

#include "rpg/inventory.hpp"
#include "world/item_data.hpp"

namespace rpg
{
// What is in the hands, by the ending of the animations for it: "1h", "1hsh" (with a shield), "dw" (two weapons), "2hsw", "bow" or "ua" (nothing).
std::string get_weapon_name(const Inventory& inventory, const world::ItemData& data);
// what the names of its sounds end with, such as "_WeaponSword1H_WeaponShield"; empty without a weapon
std::string get_weapon_sound(const Inventory& inventory, const world::ItemData& data);
// The meshes of everything that is worn, by the slot of the model. Weapons are in the hands or on the back.
// the same for the armor of a dragon
std::map<std::string, std::string> get_dragon_meshes(const Inventory& inventory, const world::ItemData& data);
std::map<std::string, std::string> get_worn_meshes(const Inventory& inventory, const world::ItemData& data, bool holds_weapons);
} // namespace rpg
