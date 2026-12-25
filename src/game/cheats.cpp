// what the cheats do, for looking at the game without playing it through
#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <utility>

#include "game/game.hpp"

namespace game
{
void Game::travel(LevelRequest place)
{
	// whatever was going on ends here
	end_dialog(true);
	message.reset();
	next_messages.clear();
	videos.clear();
	own().trader.reset();
	own().workshop.reset();
	own().open_container.reset();
	camera_shot.reset();
	cutscene = false;
	if (is_dead(acting)) heal_hero();
	level_request = std::move(place);
}

void Game::set_hero(rpg::Hero hero)
{
	own_hero() = std::move(hero);
	own().outfit_version++;
}

void Game::set_hero_level(int new_level)
{
	rpg::Hero& hero = own_hero();
	new_level = std::clamp(new_level, 1, rpg::max_level);
	const int64_t needed = rpg::get_needed_experience(new_level);
	// with all points that belong to it; going back keeps what was spent
	if (new_level > hero.level) rpg::add_experience(hero, needed - hero.experience);
	hero.level = new_level;
	hero.experience = needed;
	heal_hero();
}

void Game::add_to_hero(int stat_points, int skill_points, int gold)
{
	rpg::Hero& hero = own_hero();
	hero.stat_points = std::max(hero.stat_points + stat_points, 0);
	hero.skill_points = std::max(hero.skill_points + skill_points, 0);
	hero.gold = std::max(hero.gold + gold, 0);
}

void Game::heal_hero()
{
	rpg::Hero& hero = own_hero();
	rpg::update_bonuses(hero, item_data);
	hero.health = float(rpg::get_max_health(hero));
	hero.mana = float(rpg::get_max_mana(hero));
	hero.cooldowns.clear();
}

void Game::open_workshop(Workshop::Kind kind)
{
	own().workshop = Workshop{.kind = kind, .trainer = {}};
	if (kind != Workshop::Kind::Training) return;
	for (const auto& [name, character] : all_characters)
	{
		// the order isn't always the same
		if (!character.lessons.empty() && (own().workshop->trainer.empty() || name < own().workshop->trainer)) own().workshop->trainer = name;
	}
}

void Game::give_ingredients()
{
	constexpr int amount = 20;
	rpg::Hero& hero = own_hero();
	std::set<std::string> ingredients;
	for (const auto& [name, formula] : item_data.formulas)
	{
		known_formulas.insert(name);
		for (const world::Formula::Ingredient& ingredient : formula.ingredients) ingredients.insert(ingredient.item);
	}
	for (const auto& [name, item] : item_data.prototypes)
	{
		if (item.type == "Charm") hero.inventory.add({.prototype = name, .name = {}, .amount = 1}, item_data);
	}
	for (const std::string& name : ingredients) hero.inventory.add({.prototype = name, .name = {}, .amount = amount}, item_data);
}

void Game::teach_all_skills()
{
	for (const auto& [name, skill] : skill_data.skills)
	{
		if (skill.place && rpg::is_supported(name)) rpg::set_skill_level(own_hero(), skill_data, name, std::min(int(skill.levels.size()), rpg::max_learned_level));
	}
}

void Game::give(const std::string& prototype, int amount)
{
	if (item_data.find(prototype)) receive({.prototype = prototype, .name = {}, .amount = std::max(amount, 1)});
}

void Game::equip_hero()
{
	rpg::Hero& hero = own_hero();
	// the best for each slot, and one weapon of each kind
	std::map<std::string, const world::ItemPrototype*> best;
	std::map<std::string, std::string> names;
	const auto rate = [](const world::ItemPrototype& item) { return std::tuple(item.min_level, item.melee_armor + item.max_damage + item.max_magic_damage, item.modifiers.size() + item.skill_boosts.size()); };
	for (const auto& [name, item] : item_data.prototypes)
	{
		if (!item.can_pick_up || item.slots.empty() || item.title.empty() || item.min_level > hero.level) continue;
		const std::string kind = item.type == "Weapon" ? item.sub_type : item.type == "DragonArmor" ? std::string(rpg::dragon_slot_start) + item.slots.front() : item.slots.front();
		const world::ItemPrototype*& current = best[kind];
		// the order of the prototypes isn't always the same
		if (current && std::pair(rate(*current), names[kind]) >= std::pair(rate(item), name)) continue;
		current = &item;
		names[kind] = name;
	}
	const auto add = [&](const std::string& kind)
	{
		hero.inventory.add({.prototype = names[kind], .name = {}}, item_data);
		return hero.inventory.get_bag().size() - 1;
	};
	for (const auto& [kind, item] : best)
	{
		const std::size_t index = add(kind);
		if (item->type != "Weapon" || kind == "WeaponSword1H") hero.inventory.wear(index, item_data);
	}
	own().outfit_version++;
	heal_hero();
}

void Game::kill_enemies(float distance)
{
	if (!simulation) return;
	sim::Characters& characters = *simulation->get_characters();
	for (const sim::CharacterId enemy : characters.find_enemies(sim::CharacterId(acting), distance)) characters.kill(std::size_t(enemy - sim::first_character_id), sim::CharacterId(acting));
}

std::vector<std::string> Game::list_story_commands() const
{
	std::set<std::string> commands;
	for (const auto& [event, parameters] : story::find_expected_events(story))
	{
		const std::string* const text = event == "EngineTextEvent" && parameters.size() == 2 ? std::get_if<std::string>(&parameters[1]) : nullptr;
		if (text && !text->empty()) commands.insert(*text);
	}
	return {commands.begin(), commands.end()};
}

void Game::send_story_command(const std::string& command)
{
	raise("EngineTextEvent", {std::string("ENGINE_Divinity"), command});
}

void Game::show_all_markers()
{
	for (const world::Marker& marker : map_data.markers)
	{
		if (!marker.belongs_to_story) known_markers.insert(marker.name);
	}
}
} // namespace game
