#include "rpg/hero.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <string_view>
#include <utility>

namespace rpg
{
namespace
{
// the original's, from rpgstats_formulas.xml
constexpr int base_health = 60;
constexpr int health_per_level = 4;
constexpr int health_per_vitality = 7;
constexpr int base_mana = 60;
constexpr int mana_per_level = 4;
constexpr int mana_per_spirit = 7;
constexpr float damage_per_stat = 0.5f;

// How many enemies of one's own level a level takes. The original doesn't tell; with what its quests give, this fits the levels of its regions.
constexpr int kills_per_level = 20;
constexpr int stat_points_per_level = 4;
constexpr int skill_points_per_level = 1;

Range add_bonus(Range damage, int stat)
{
	// the first point is what everybody has
	const int bonus = int(std::lround(float(std::max(stat - 1, 0)) * damage_per_stat));
	return {.min = damage.min + bonus, .max = damage.max + bonus};
}

constexpr std::array<std::string_view, 3> health_types{"healing", "rejuvenation", "food"};
constexpr std::array<std::string_view, 3> mana_types{"revitalising", "rejuvenation", "drink"};

// how much of it the item gives back
int get_restored(const world::ItemPrototype& prototype, std::span<const std::string_view> types)
{
	int sum = 0;
	for (const world::ItemEffect& effect : prototype.effects)
	{
		if (std::ranges::contains(types, effect.type)) sum += int(effect.value);
	}
	return sum;
}

std::optional<std::size_t> find_item(const Hero& hero, const world::ItemData& data, std::span<const std::string_view> types, float missing)
{
	std::optional<std::size_t> best;
	int best_amount = 0;
	if (missing < 1.0f) return best;
	const std::vector<ItemStack>& bag = hero.inventory.get_bag();
	for (std::size_t i = 0; i < bag.size(); i++)
	{
		const world::ItemPrototype* const prototype = data.find(bag[i].prototype);
		// the story may still need those with a name
		const int amount = prototype && bag[i].name.empty() ? get_restored(*prototype, types) : 0;
		if (amount <= 0) continue;
		const bool is_enough = float(amount) >= missing;
		const bool was_enough = float(best_amount) >= missing;
		if (best && (is_enough != was_enough ? was_enough : is_enough ? amount >= best_amount : amount <= best_amount)) continue;
		best = i;
		best_amount = amount;
	}
	return best;
}
} // namespace

float Bonuses::get_points(const std::string& type) const
{
	const auto found = points.find(type);
	return found == points.end() ? 0.0f : found->second;
}

float Bonuses::apply(const std::string& type, float value) const
{
	const auto percent = percents.find(type);
	return value * (1.0f + (percent == percents.end() ? 0.0f : percent->second / 100.0f)) + get_points(type);
}

namespace
{
void add_modifiers(Bonuses& bonuses, const world::ItemPrototype& prototype)
{
	for (const world::ItemPrototype::Modifier& modifier : prototype.modifiers) (modifier.is_percent ? bonuses.percents : bonuses.points)[modifier.type] += modifier.value;
	for (const world::ItemPrototype::SkillBoost& boost : prototype.skill_boosts) bonuses.skills[boost.skill] += boost.levels;
}

void add_enchantment(Bonuses& bonuses, const world::ItemEffect& effect)
{
	// those that only change values, and which ones
	constexpr std::array<std::pair<std::string_view, const char*>, 9> values{{{"rmelee", "meleeresistanceflatmods"}, {"rranged", "rangedresistanceflatmods"}, {"rmagic", "magicresistanceflatmods"}, {"lifeline", "hpflatmods"}, {"endurance", "endflatmods"}, {"hatemonger", "critchance"}, {"mxtradmg", "magicdamageflatmods"}, {"nxtradmg", "meleedamageflatmods"}, {"auraheal", "hpregeneration"}}};
	const auto value = std::ranges::find(values, std::string_view(effect.type), &std::pair<std::string_view, const char*>::first);
	if (value == values.end())
	{
		bonuses.effects.push_back(effect);
		return;
	}
	// this one is for a second, the others of its kind for a minute
	bonuses.points[value->second] += effect.type == "auraheal" ? effect.value * 60.0f : effect.value;
	if (effect.type == "nxtradmg") bonuses.points["rangeddamageflatmods"] += effect.value;
}
} // namespace

void update_bonuses(Hero& hero, const world::ItemData& data)
{
	Bonuses bonuses;
	for (const auto& [slot, stack] : hero.inventory.get_worn())
	{
		const world::ItemPrototype* const prototype = data.find(stack.prototype);
		if (!prototype || is_dragon_slot(slot) != hero.dragon.has_value()) continue;
		add_modifiers(bonuses, *prototype);
		for (const std::string& name : stack.charms)
		{
			if (const world::ItemPrototype* const charm = data.find(name)) add_modifiers(bonuses, *charm);
		}
		for (const std::vector<std::string>* const names : {&prototype->enchantments, &stack.enchantments})
		{
			for (const std::string& name : *names)
			{
				if (const auto effect = data.enchantments.find(name); effect != data.enchantments.end()) add_enchantment(bonuses, effect->second);
			}
		}
	}
	hero.bonuses = std::move(bonuses);
	hero.health = std::min(hero.health, float(get_max_health(hero)));
	hero.mana = std::min(hero.mana, float(get_max_mana(hero)));
}

void set_dragon(Hero& hero, std::optional<world::DragonStats> stats, const world::ItemData& data)
{
	const float health_part = hero.health / float(get_max_health(hero));
	const float mana_part = hero.mana / float(get_max_mana(hero));
	hero.dragon = std::move(stats);
	update_bonuses(hero, data);
	hero.health = float(get_max_health(hero)) * health_part;
	hero.mana = float(get_max_mana(hero)) * mana_part;
}

namespace
{
float get_resistance(const Hero& hero, const std::string& name, int stat)
{
	// the original doesn't tell how much it is
	constexpr float part_of_stat = 0.4f;
	constexpr float half = 30.0f;
	constexpr float max_resistance = 0.75f;
	const float value = std::max(hero.bonuses.apply(name + "percentilemods", float(stat) * part_of_stat) + hero.bonuses.get_points(name + "flatmods"), 0.0f);
	return std::min(value / (value + half), max_resistance);
}
} // namespace

float get_body_resistance(const Hero& hero)
{
	return get_resistance(hero, "conditionedbody", get_stats(hero).strength);
}

float get_will_resistance(const Hero& hero)
{
	return get_resistance(hero, "indomitablewill", get_stats(hero).intelligence);
}

void switch_weapons(Hero& hero, const world::ItemData& data)
{
	std::vector<ItemStack> current;
	for (const char* const slot : {"handR", "handL"})
	{
		const auto weapon = hero.inventory.get_worn().find(slot);
		if (weapon == hero.inventory.get_worn().end()) continue;
		current.push_back(weapon->second);
		hero.inventory.take_off(slot, data);
	}
	for (const ItemStack& weapon : hero.other_weapons)
	{
		const std::vector<ItemStack>& bag = hero.inventory.get_bag();
		const auto found = std::ranges::find_if(bag, [&](const ItemStack& stack) { return stack.prototype == weapon.prototype && stack.name == weapon.name && stack.enchantments == weapon.enchantments && stack.charms == weapon.charms; });
		if (found != bag.end()) hero.inventory.wear(std::size_t(found - bag.begin()), data);
	}
	hero.other_weapons = std::move(current);
	hero.has_second_weapons = !hero.has_second_weapons;
}

Stats get_stats(const Hero& hero)
{
	Stats stats = hero.stats;
	for (const auto& [type, stat] : {std::pair("vitality", &stats.vitality), std::pair("strength", &stats.strength), std::pair("dexterity", &stats.dexterity), std::pair("intelligence", &stats.intelligence), std::pair("stamina", &stats.spirit)}) *stat = int(std::lround(hero.bonuses.apply(type, float(*stat))));
	for (const ActiveEffect& effect : hero.effects)
	{
		if (effect.type == "strength") stats.strength += int(effect.value);
		else if (effect.type == "dexterity") stats.dexterity += int(effect.value);
		else if (effect.type == "intelligence") stats.intelligence += int(effect.value);
	}
	return stats;
}

bool can_consume(const world::ItemPrototype& prototype)
{
	return !prototype.effects.empty();
}

void consume(Hero& hero, const world::ItemPrototype& prototype)
{
	for (const world::ItemEffect& effect : prototype.effects)
	{
		std::erase_if(hero.effects, [&](const ActiveEffect& other) { return other.type == effect.type; });
		const float duration = float(std::max(effect.seconds, 1));
		hero.effects.push_back({.type = effect.type, .value = float(effect.value), .duration = duration, .seconds = duration});
	}
}

void tick_effects(Hero& hero, float seconds)
{
	for (ActiveEffect& effect : hero.effects)
	{
		const float amount = effect.value * std::min(seconds, effect.seconds) / effect.duration;
		if (std::ranges::contains(health_types, effect.type)) hero.health = std::min(hero.health + amount, float(get_max_health(hero)));
		if (std::ranges::contains(mana_types, effect.type)) hero.mana = std::min(hero.mana + amount, float(get_max_mana(hero)));
		effect.seconds -= seconds;
	}
	std::erase_if(hero.effects, [](const ActiveEffect& effect) { return effect.seconds <= 0.0f; });
}

bool restores_health(const world::ItemPrototype& prototype)
{
	return get_restored(prototype, health_types) > 0;
}

bool restores_mana(const world::ItemPrototype& prototype)
{
	return get_restored(prototype, mana_types) > 0;
}

std::optional<std::size_t> find_health_item(const Hero& hero, const world::ItemData& data)
{
	return find_item(hero, data, health_types, float(get_max_health(hero)) - hero.health);
}

std::optional<std::size_t> find_mana_item(const Hero& hero, const world::ItemData& data)
{
	return find_item(hero, data, mana_types, float(get_max_mana(hero)) - hero.mana);
}

int get_max_health(const Hero& hero)
{
	const int health = base_health + health_per_level * hero.level + health_per_vitality * (hero.dragon ? hero.dragon->vitality : get_stats(hero).vitality);
	return std::max(int(std::lround(float(health) * (1.0f + hero.bonuses.get_points("hppercentilemods") / 100.0f) + hero.bonuses.get_points("hpflatmods"))), 1);
}

int get_max_mana(const Hero& hero)
{
	const int mana = base_mana + mana_per_level * hero.level + mana_per_spirit * (hero.dragon ? hero.dragon->spirit : get_stats(hero).spirit);
	return std::max(int(std::lround(float(mana) * (1.0f + hero.bonuses.get_points("endpercentilemods") / 100.0f) + hero.bonuses.get_points("endflatmods"))), 1);
}

Range get_damage(const Hero& hero, const world::ItemData& data)
{
	// fists
	Range damage{.min = 1, .max = 2};
	bool has_weapon = false;
	bool is_bow = false;
	for (const auto& [slot, stack] : hero.inventory.get_worn())
	{
		const world::ItemPrototype* const prototype = data.find(stack.prototype);
		if (!prototype || prototype->max_damage <= 0) continue;
		if (!has_weapon) damage = {};
		has_weapon = true;
		is_bow = is_bow || prototype->sub_type == "WeaponBow";
		damage.min += prototype->min_damage;
		damage.max += prototype->max_damage;
	}
	const int more = int(hero.bonuses.get_points(is_bow ? "rangeddamageflatmods" : "meleedamageflatmods"));
	damage = {.min = damage.min + more, .max = damage.max + more};
	return add_bonus(damage, is_bow ? get_stats(hero).dexterity : get_stats(hero).strength);
}

Range get_magic_damage(const Hero& hero, const world::ItemData& data)
{
	Range damage;
	for (const auto& [slot, stack] : hero.inventory.get_worn())
	{
		const world::ItemPrototype* const prototype = data.find(stack.prototype);
		if (!prototype) continue;
		damage.min += prototype->min_magic_damage;
		damage.max += prototype->max_magic_damage;
	}
	const int more = int(hero.bonuses.get_points("magicdamageflatmods"));
	damage = {.min = damage.min + more, .max = damage.max + more};
	return add_bonus(damage, get_stats(hero).intelligence);
}

Armor get_armor(const Hero& hero, const world::ItemData& data)
{
	Armor armor{.melee = int(hero.bonuses.get_points("meleeresistanceflatmods")), .ranged = int(hero.bonuses.get_points("rangedresistanceflatmods")), .magic = int(hero.bonuses.get_points("magicresistanceflatmods"))};
	for (const auto& [slot, stack] : hero.inventory.get_worn())
	{
		const world::ItemPrototype* const prototype = data.find(stack.prototype);
		if (!prototype) continue;
		armor.melee += prototype->melee_armor;
		armor.ranged += prototype->ranged_armor;
		armor.magic += prototype->magic_armor;
	}
	for (const ActiveEffect& effect : hero.effects)
	{
		if (effect.type != "mmr") continue;
		armor.melee += int(effect.value);
		armor.ranged += int(effect.value);
		armor.magic += int(effect.value);
	}
	return armor;
}

int get_kill_experience(int level)
{
	// close to what the original's characters have, for all levels
	return 2 * level * level + 7 * level + 4;
}

int64_t get_needed_experience(int level)
{
	int64_t sum = 0;
	for (int i = 1; i < level; i++) sum += int64_t(kills_per_level) * get_kill_experience(i);
	return sum;
}

int add_experience(Hero& hero, int64_t experience)
{
	hero.experience += std::max<int64_t>(experience, 0);
	int gained = 0;
	while (hero.level < max_level && hero.experience >= get_needed_experience(hero.level + 1))
	{
		hero.level++;
		hero.stat_points += stat_points_per_level;
		hero.skill_points += skill_points_per_level;
		gained++;
	}
	if (gained > 0)
	{
		hero.health = float(get_max_health(hero));
		hero.mana = float(get_max_mana(hero));
	}
	return gained;
}
} // namespace rpg
