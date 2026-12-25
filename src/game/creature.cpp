// the creature that players make with a necromancer
#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <utility>

#include "formats/text.hpp"
#include "game/game.hpp"
#include "rpg/creature.hpp"

namespace game
{
namespace
{
constexpr const char* prototype_name = "necromancercreature";
// that calls it
constexpr const char* skull = "it_unique_crystal_skull";
} // namespace

bool Game::can_call_creature() const
{
	return heroes.front().inventory.count(skull) > 0;
}

void Game::call_open_necromancy(Values)
{
	workshop = Workshop{.kind = Workshop::Kind::Necromancy, .trainer = {}};
}

void Game::call_creature()
{
	if (!simulation || is_dead(0)) return;
	if (!can_call_creature()) return show_notice("Without the crystal skull, no creature hears you.");
	if (has_creature)
	{
		has_creature = false;
		return remove_creature();
	}
	if (is_dragon()) return show_notice("It can't fly.");
	if (tick_count < creature_tick) return show_notice("Your creature needs some time to recover.");
	has_creature = true;
	add_creature();
}

void Game::add_creature()
{
	const auto prototype = character_prototypes.find(prototype_name);
	if (!simulation || prototype == character_prototypes.end()) return;
	remove_creature();
	const sim::PlayerState& player = simulation->get_player(0);
	world::Character creature = rpg::make_creature(heroes.front(), item_data, skill_data, prototype->second);
	// The original only tells that the two necromancers make it better in different ways.
	constexpr float extra_health_percent = 20.0f;
	constexpr float damage_factor = 1.15f;
	world::CombatValues& combat = creature.combat;
	if (staging.creature_bonus == 0) combat.extra_health_percent += extra_health_percent;
	else if (staging.creature_bonus == 1)
	{
		for (int* const value : {&combat.min_melee_damage, &combat.max_melee_damage, &combat.min_ranged_damage, &combat.max_ranged_damage, &combat.min_magic_damage, &combat.max_magic_damage}) *value = int(std::lround(float(*value) * damage_factor));
	}
	creature.name = creature_name;
	creature.level_directory = level_name;
	creature.direction = glm::vec3(std::sin(player.yaw), std::cos(player.yaw), 0.0f);
	// at the side, unless there is a wall
	constexpr float distance = 1.8f;
	const glm::vec3 side(creature.direction.y, -creature.direction.x, 0.0f);
	const float free_distance = collision->cast_sphere(player.position + glm::vec3(0.0f, 0.0f, 1.0f), std::min(creature.radius, 0.5f), side, distance).value_or(distance);
	creature.position = player.position + side * std::max(free_distance - 0.2f, 0.0f);
	add_effect({.name = "Summon_Cast_D", .position = creature.position, .yaw = player.yaw});
	add_sound({.kind = Sound::Kind::Event, .name = "Skill_SummonCreature_Cast", .other_name = {}, .object = formats::to_lower(creature_name)});
	simulation->get_characters()->add(std::move(creature));
}

void Game::remove_creature()
{
	const std::optional<std::size_t> index = find_character(formats::to_lower(creature_name));
	if (!index) return;
	sim::Characters& characters = *simulation->get_characters();
	const sim::CharacterState& state = characters.get_state(*index);
	if (!state.is_on_stage) return;
	if (!state.is_dead)
	{
		add_effect({.name = "Unsummon_Cast_D", .position = state.position});
		add_sound({.kind = Sound::Kind::Event, .name = "Skill_UnsummonCreature_Cast", .other_name = {}, .object = formats::to_lower(creature_name)});
	}
	characters.set_on_stage(*index, false);
}

void Game::tick_creature()
{
	constexpr double recovery_seconds = 45.0;
	constexpr float max_distance = 60.0f;
	if (!has_creature) return;
	const std::optional<std::size_t> index = find_character(formats::to_lower(creature_name));
	const sim::Characters& characters = *simulation->get_characters();
	const bool is_here = index && characters.get_state(*index).is_on_stage;
	if (is_here && characters.get_state(*index).is_dead)
	{
		// its body lies there until it is called again
		has_creature = false;
		creature_tick = tick_count + uint64_t(recovery_seconds * double(sim::ticks_per_second));
		return show_notice("Your creature has fallen.");
	}
	if (is_dragon())
	{
		if (is_here) remove_creature();
		return;
	}
	// it comes along through doors, and doesn't get lost
	const bool is_lost = is_here && glm::distance(characters.get_state(*index).position, simulation->get_player(0).position) > max_distance;
	if ((!is_here || is_lost) && simulation->get_player(0).is_on_ground) add_creature();
}

void Game::give_creature()
{
	const rpg::Hero& hero = heroes.front();
	if (!can_call_creature()) receive({.prototype = skull, .name = {}, .amount = 1});
	// the best ones that the hero can use, of all kinds
	std::map<std::string, std::pair<int, std::string>> best;
	for (const auto& [name, item] : item_data.prototypes)
	{
		if (item.type != "Limb" || item.min_level > hero.level) continue;
		std::pair<int, std::string>& current = best[name.substr(0, name.find_last_of('_'))];
		current = std::max(current, std::pair(item.min_level, name));
	}
	for (const auto& [kind, limb] : best) heroes.front().inventory.add({.prototype = limb.second, .name = {}, .amount = 1}, item_data);
}
} // namespace game
