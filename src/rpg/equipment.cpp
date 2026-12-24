#include "rpg/equipment.hpp"

namespace rpg
{
namespace
{
constexpr const char* left_hand = "handL";
constexpr const char* right_hand = "handR";

// where a weapon is while nobody fights
const char* get_back_slot(const world::ItemPrototype& prototype, const std::string& slot)
{
	if (prototype.sub_type == "WeaponBow") return "weaponSlotBack4";
	if (prototype.sub_type == "WeaponShield") return "weaponSlotBack3";
	return slot == right_hand ? "weaponSlotBack" : "weaponSlotBack2";
}
} // namespace

std::string get_weapon_name(const Inventory& inventory, const world::ItemData& data)
{
	const auto get_type = [&](const char* slot) -> std::string
	{
		const auto stack = inventory.get_worn().find(slot);
		const world::ItemPrototype* const prototype = stack == inventory.get_worn().end() ? nullptr : data.find(stack->second.prototype);
		return prototype ? prototype->sub_type : std::string();
	};
	const std::string right = get_type(right_hand);
	const std::string left = get_type(left_hand);
	if (right == "WeaponBow" || left == "WeaponBow") return "bow";
	if (right.ends_with("2H") || left.ends_with("2H")) return "2hsw";
	if (right.ends_with("1H") && left.ends_with("1H")) return "dw";
	if (right.ends_with("1H") || left.ends_with("1H")) return right == "WeaponShield" || left == "WeaponShield" ? "1hsh" : "1h";
	return "ua";
}

std::string get_weapon_sound(const Inventory& inventory, const world::ItemData& data)
{
	std::string weapon;
	std::string shield;
	for (const char* const slot : {right_hand, left_hand})
	{
		const auto stack = inventory.get_worn().find(slot);
		const world::ItemPrototype* const prototype = stack == inventory.get_worn().end() ? nullptr : data.find(stack->second.prototype);
		if (!prototype) continue;
		if (prototype->sub_type == "WeaponShield") shield = "_" + prototype->sub_type;
		else if (weapon.empty() && prototype->type == "Weapon") weapon = "_" + prototype->sub_type;
	}
	return weapon + shield;
}

std::map<std::string, std::string> get_worn_meshes(const Inventory& inventory, const world::ItemData& data, bool holds_weapons)
{
	std::map<std::string, std::string> meshes;
	for (const auto& [slot, stack] : inventory.get_worn())
	{
		const world::ItemPrototype* const prototype = data.find(stack.prototype);
		if (!prototype || prototype->mesh.empty() || is_dragon_slot(slot)) continue;
		meshes[(slot == left_hand || slot == right_hand) && !holds_weapons ? get_back_slot(*prototype, slot) : slot] = prototype->mesh;
	}
	return meshes;
}

std::map<std::string, std::string> get_dragon_meshes(const Inventory& inventory, const world::ItemData& data)
{
	std::map<std::string, std::string> meshes;
	for (const auto& [slot, stack] : inventory.get_worn())
	{
		const world::ItemPrototype* const prototype = data.find(stack.prototype);
		if (prototype && !prototype->mesh.empty() && is_dragon_slot(slot)) meshes[slot.substr(dragon_slot_start.size())] = prototype->mesh;
	}
	return meshes;
}
} // namespace rpg
