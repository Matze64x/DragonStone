// what players can do as dragons
#include <algorithm>
#include <cmath>

#include "game/game.hpp"

namespace game
{
namespace
{
constexpr const char* fire_skill = "dragon fireball";
constexpr const char* player_object = "CHARACTER_Player";
// from the middle of its body
constexpr float mouth_distance = 4.0f;
constexpr float body_height = 2.2f;
} // namespace

bool Game::is_dragon() const
{
	return simulation && simulation->get_player(0).is_dragon;
}

std::optional<std::string> Game::find_dragon_obstacle() const
{
	if (is_dragon()) return std::nullopt;
	if (!can_be_dragon && !cheats.is_dragon_allowed) return "You can't become a dragon here.";
	if (simulation->get_player(0).is_swimming) return "You can't become a dragon in the water.";
	const glm::vec3 position = simulation->get_player(0).position;
	const bool is_in_zone = std::ranges::any_of(triggers.dragon_zones, [&](const auto& entry) { return !disabled_dragon_zones.contains(entry.first) && glm::distance(entry.second.position, position) < entry.second.radius && is_here(entry.second.level_directory); });
	return is_in_zone ? std::optional<std::string>("Something here keeps dragons away.") : std::nullopt;
}

void Game::change_form()
{
	if (!simulation || is_dead(0)) return;
	const bool becomes_dragon = !is_dragon();
	if (!simulation->set_dragon(0, becomes_dragon)) return show_notice("There isn't enough room for a dragon.");
	end_hiding();
	wanted_skill.reset();
	open_container.reset();
	const sim::PlayerState& player = simulation->get_player(0);
	// it stays where it happens, as the dragon is fast; the other effects of the game for this are parts of a scene
	add_effect({.name = "DragonMorph_Flash", .position = player.position, .yaw = player.yaw});
	if (becomes_dragon) add_effect({.name = "DragonMorph_Ring", .position = player.position, .yaw = player.yaw});
	add_sound({.kind = Sound::Kind::Event, .name = becomes_dragon ? "Player_MorphToDragon" : "Player_MorphFromDragon", .other_name = becomes_dragon ? "MorphToDragon" : "MorphFromDragon", .object = "player"});
	outfit_version++;
	raise("CharacterTextEvent", {std::string(player_object), std::string(becomes_dragon ? "Player_Morph2Dragon" : "Player_Morph2Human")});
}

void Game::tick_dragon(const PlayerInput& input)
{
	if (!is_dragon() || is_dead(0)) return;
	rpg::Hero& hero = heroes.front();
	const world::Skill* const skill = skill_data.find(fire_skill);
	if (!input.movement.attacks || !skill || skill->levels.empty() || tick_count < next_fire_tick) return;
	const std::size_t level_index = std::size_t(std::clamp(rpg::get_skill_level(hero, fire_skill), 1, int(skill->levels.size())) - 1);
	const world::Skill::Level& fire = skill->levels[level_index];
	const float cost = cheats.has_free_skills ? 0.0f : float(fire.cost);
	if (hero.mana < cost) return;
	hero.mana -= cost;
	// the parameters: speed, time between two of them, the size of the explosion (5), burning (10, 11) and the damage (12, 13)
	next_fire_tick = tick_count + uint64_t(std::max(fire.get(2), 0.1f) * float(sim::ticks_per_second));
	const sim::PlayerState& player = simulation->get_player(0);
	const glm::vec3 view(std::sin(player.yaw), std::cos(player.yaw), 0.0f);
	const glm::vec3 aim = glm::length(input.movement.aim) > 0.01f ? glm::normalize(input.movement.aim) : view;
	constexpr float deadly_damage = 1.0e6f;
	const float damage = cheats.kills_at_once ? deadly_damage : fire.get(12) + (fire.get(13) - fire.get(12)) * random.next_float();
	sim::Impact impact{.kind = rpg::DamageKind::Magic, .strength = 0.0f, .extra_damage = damage, .flight_look = "FireBall_Travel_Heavy", .end_look = "FireBall_Impact"};
	if (fire.get(10) > 0.0f && fire.get(11) > 0.0f) impact.condition = sim::Condition{.kind = sim::Condition::Kind::Burning, .seconds = fire.get(11), .value = damage * 0.1f, .chance = fire.get(10), .look = "Burning"};
	constexpr float usual_speed = 60.0f;
	simulation->get_characters()->shoot_from(0, player.position + glm::vec3(0.0f, 0.0f, body_height) + aim * mouth_distance, aim, usual_speed, impact, fire.get(5));
	add_sound({.kind = Sound::Kind::Event, .name = "Skill_Dragonball_Cast", .other_name = "Skill_Fireball_Cast", .object = "player"});
}
} // namespace game
