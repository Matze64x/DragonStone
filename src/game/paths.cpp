// The way that a hero chooses in the intro: wizard, ranger or warrior. For the original's story there is only one hero, whose way it remembers and gives the things for it. Here everybody
// has an own one, so the engine gives them, and the story only gets to know that somebody has chosen.
#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <string_view>

#include "formats/text.hpp"
#include "game/game.hpp"
#include "rpg/skills.hpp"

namespace game
{
namespace
{
struct Way
{
	rpg::Path path;
	// in lower case
	std::string_view event;
	std::string_view skill;
	std::string_view weapon;
	// the item of the level that the story would give instead
	std::string_view original;
	rpg::Stats stats;
};
constexpr std::array<Way, 3> ways{{
	{rpg::Path::Wizard, "player_chose_way_of_the_wizard", "fireball", "eq_weapons_tutorial_mace", "tut_mage_weapon", {.vitality = 1, .strength = 1, .dexterity = 1, .intelligence = 4, .spirit = 1}},
	{rpg::Path::Ranger, "player_chose_way_of_the_ranger", "poison arrows", "eq_weapons_tutorial_bow", "tut_ranger_weapon", {.vitality = 1, .strength = 1, .dexterity = 4, .intelligence = 1, .spirit = 1}},
	{rpg::Path::Warrior, "player_chose_way_of_the_warrior", "whirlwind", "eq_weapons_tutorial_sword", "tut_warrior_weapon", {.vitality = 1, .strength = 4, .dexterity = 1, .intelligence = 1, .spirit = 1}}
}};

const Way* find_way(rpg::Path path)
{
	const auto way = std::ranges::find(ways, path, &Way::path);
	return way == ways.end() ? nullptr : &*way;
}

void change_stats(rpg::Stats& stats, const rpg::Stats& change, int factor)
{
	for (int rpg::Stats::* const stat : {&rpg::Stats::vitality, &rpg::Stats::strength, &rpg::Stats::dexterity, &rpg::Stats::intelligence, &rpg::Stats::spirit}) stats.*stat = std::max(stats.*stat + change.*stat * factor, 0);
}
} // namespace

std::optional<rpg::Path> Game::find_path(const std::string& event)
{
	const auto way = std::ranges::find(ways, formats::to_lower(event), &Way::event);
	return way == ways.end() ? std::nullopt : std::optional(way->path);
}

bool Game::is_gift_of_path(const std::string& name)
{
	const std::string wanted = formats::to_lower(name);
	return std::ranges::any_of(ways, [&](const Way& way) { return way.skill == wanted || way.original == wanted; });
}

void Game::choose_path(std::size_t player, rpg::Path path)
{
	const ActingGuard guard(*this, player);
	choose_path(path);
}

void Game::choose_path(rpg::Path path)
{
	rpg::Hero& hero = own_hero();
	if (hero.path == path) return;
	if (hero.path == rpg::Path::Finished) return show_notice("You have found your way long ago.");
	const Way* const next = find_way(path);
	if (!next) return;
	const auto change_skill = [&](const Way& way, int change)
	{
		const std::string name(way.skill);
		rpg::give_skill_level(hero, skill_data, name, std::max(rpg::get_learned_level(hero, name) + change, 0));
	};
	if (const Way* const last = find_way(hero.path))
	{
		change_stats(hero.stats, last->stats, -1);
		change_skill(*last, -1);
		hero.inventory.remove(last->weapon, 1);
	}
	hero.path = path;
	change_stats(hero.stats, next->stats, 1);
	change_skill(*next, 1);
	if (item_data.find(next->weapon))
	{
		receive({.prototype = std::string(next->weapon), .name = {}, .amount = 1});
		const std::vector<rpg::ItemStack>& bag = hero.inventory.get_bag();
		const auto weapon = std::ranges::find(bag, next->weapon, &rpg::ItemStack::prototype);
		if (weapon != bag.end()) hero.inventory.wear(std::size_t(weapon - bag.begin()), item_data);
	}
	own().outfit_version++;
	last_chooser = acting;
	heal_hero();
}

void Game::finish_path()
{
	if (own_hero().path != rpg::Path::None || is_intro()) return;
	own_hero().path = rpg::Path::Finished;
	// as much as each of the ways gives; in Flames of Vengeance, the hero has got everything already
	constexpr int stat_points = 8;
	constexpr int skill_points = 1;
	if (setup.episode == world::Episode::EgoDraconis) add_to_hero(stat_points, skill_points, 0);
}

bool Game::can_leave_intro()
{
	if (std::ranges::none_of(heroes, [](const rpg::Hero& hero) { return hero.path == rpg::Path::None; })) return true;
	const std::size_t player = acting;
	for_everyone([&]
	{
		if (own_hero().path == rpg::Path::None) show_notice("Choose your way first: Alberic teaches magic, Aravir the bow and Gawain the sword. The others wait for you.");
		else if (acting == player) show_notice("Not everybody has chosen a way yet.");
	});
	return false;
}
} // namespace game
