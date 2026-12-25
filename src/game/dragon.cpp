// what players can do as dragons
#include <algorithm>
#include <cmath>
#include <iterator>
#include <optional>
#include <string>
#include <utility>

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
constexpr const char* shield_effect = "dragon shield";
constexpr const char* shield_look = "DragonShield_Active";

// what its armor adds
float get_percent(const rpg::Hero& hero, const std::string& type)
{
	const auto percent = hero.bonuses.percents.find(type);
	return percent == hero.bonuses.percents.end() ? 0.0f : percent->second;
}
} // namespace

bool Game::is_dragon(std::size_t player) const
{
	return simulation && simulation->get_player(player).is_dragon;
}

std::optional<std::string> Game::find_dragon_obstacle() const
{
	if (is_dragon(acting)) return std::nullopt;
	if (!can_be_dragon && !cheats.is_dragon_allowed) return "You can't become a dragon here.";
	if (own_state().is_swimming) return "You can't become a dragon in the water.";
	const glm::vec3 position = own_state().position;
	const bool is_in_zone = std::ranges::any_of(triggers.dragon_zones, [&](const auto& entry) { return !disabled_dragon_zones.contains(entry.first) && glm::distance(entry.second.position, position) < entry.second.radius && is_here(entry.second.level_directory); });
	return is_in_zone ? std::optional<std::string>("Something here keeps dragons away.") : std::nullopt;
}

void Game::change_form()
{
	if (!simulation || is_dead(acting)) return;
	const bool becomes_dragon = !is_dragon(acting);
	if (!simulation->set_dragon(acting, becomes_dragon)) return show_notice("There isn't enough room for a dragon.");
	end_hiding();
	update_dragon();
	own().wanted_skill.reset();
	own().open_container.reset();
	const sim::PlayerState& player = own_state();
	// it stays where it happens, as the dragon is fast; the other effects of the game for this are parts of a scene
	add_effect({.name = "DragonMorph_Flash", .position = player.position, .yaw = player.yaw});
	if (becomes_dragon) add_effect({.name = "DragonMorph_Ring", .position = player.position, .yaw = player.yaw});
	add_sound({.kind = Sound::Kind::Event, .name = becomes_dragon ? "Player_MorphToDragon" : "Player_MorphFromDragon", .other_name = becomes_dragon ? "MorphToDragon" : "MorphFromDragon", .object = get_own_name()});
	own().outfit_version++;
	raise("CharacterTextEvent", {std::string(player_object), std::string(becomes_dragon ? "Player_Morph2Dragon" : "Player_Morph2Human")});
}

void Game::update_dragon()
{
	rpg::Hero& hero = own_hero();
	if (is_dragon(acting))
	{
		if (hero.dragon && hero.dragon->level == hero.level) return;
		// the last one that there is for the level
		const auto next = std::ranges::upper_bound(dragon_stats, hero.level, {}, &world::DragonStats::level);
		world::DragonStats stats = next == dragon_stats.begin() ? world::DragonStats() : *std::prev(next);
		stats.level = hero.level;
		rpg::set_dragon(hero, stats, item_data);
	}
	else if (hero.dragon)
	{
		end_dragon_shield();
		rpg::set_dragon(hero, std::nullopt, item_data);
	}
}

bool Game::knows_dragon_skill(std::size_t player) const
{
	return std::ranges::any_of(heroes.at(player).skills, [](const auto& skill) { return skill.second > 0 && rpg::is_dragon_skill(skill.first); });
}

void Game::end_dragon_shield()
{
	if (std::erase_if(own_hero().effects, [](const rpg::ActiveEffect& effect) { return effect.type == shield_effect; }) == 0) return;
	std::erase_if(lasting_effects, [](const LastingEffect& lasting) { return lasting.effect.name == shield_look; });
	add_sound({.kind = Sound::Kind::Event, .name = "Status_Shield_Exit", .other_name = {}, .object = get_own_name()});
}

float Game::absorb_damage(float damage)
{
	rpg::Hero& hero = own_hero();
	if (!hero.dragon) return damage;
	damage /= 1.0f + (hero.dragon->defence + get_percent(hero, "flyingdefence")) / 100.0f;
	const auto shield = std::ranges::find(hero.effects, std::string(shield_effect), &rpg::ActiveEffect::type);
	if (shield == hero.effects.end()) return damage;
	// the value is what it still holds off
	const float absorbed = std::min(damage, shield->value);
	shield->value -= absorbed;
	if (shield->value <= 0.0f) end_dragon_shield();
	return damage - absorbed;
}

float Game::get_dragon_damage(float damage) const
{
	constexpr float deadly_damage = 1.0e6f;
	const rpg::Hero& hero = own_hero();
	return cheats.kills_at_once ? deadly_damage : damage * (1.0f + (hero.dragon ? hero.dragon->offence + get_percent(hero, "flyingoffence") : 0.0f) / 100.0f);
}

glm::vec3 Game::find_mouth(glm::vec3 aim) const
{
	return own_state().position + glm::vec3(0.0f, 0.0f, body_height) + aim * mouth_distance;
}

void Game::use_dragon_skill(const std::string& name, glm::vec3 aim)
{
	const sim::CharacterId player = sim::CharacterId(acting);
	rpg::Hero& hero = own_hero();
	const world::Skill::Level* const learned = rpg::find_skill_level(hero, skill_data, name);
	if (!learned) return;
	sim::Characters& characters = *simulation->get_characters();
	const sim::PlayerState& state = own_state();
	aim = glm::length(aim) > 0.01f ? glm::normalize(aim) : glm::vec3(std::sin(state.yaw), std::cos(state.yaw), 0.0f);
	const sim::CharacterId enemy = characters.find_focus(player, aim);
	const auto is_enemy_building = [&] { return characters.get_source(std::size_t(enemy - sim::first_character_id)).building.has_value(); };
	const auto get = [&](std::size_t parameter) { return learned->get(parameter); };
	std::string look;
	if (name == "dragon super fireball" || name == "island cleaner")
	{
		// speed, damage (3), size of the explosion (5) and seconds of burning (11)
		const float damage = get_dragon_damage(get(3));
		const sim::Impact impact{.kind = rpg::DamageKind::Magic, .strength = 0.0f, .extra_damage = damage, .condition = sim::Condition{.kind = sim::Condition::Kind::Burning, .seconds = get(11), .value = damage * 0.03f, .look = "Burning"}, .flight_look = "FlyingAttackTravel8", .end_look = name == "island cleaner" ? "IslandCleaner_Impact" : "FF_Destruct_A"};
		characters.shoot_from(player, find_mouth(aim), aim, std::max(get(1), 1.0f), impact, get(5), enemy);
	}
	else if (name == "zeppelin barrage")
	{
		// The skill has no values: whatever is protected shoots at what the player points to, with its own weapon.
		constexpr int shots = 8;
		constexpr float explosion_radius = 12.0f;
		constexpr float spread = 0.08f;
		const std::vector<std::size_t> helpers = list_escorts();
		const auto helper = std::ranges::find_if(helpers, [&](std::size_t i) { return !characters.get_state(i).is_dead && characters.get_state(i).is_on_stage; });
		if (enemy == sim::no_character || helper == helpers.end()) return show_notice("There is nothing to bombard.");
		const world::Character& source = characters.get_source(*helper);
		const glm::vec3 start = characters.get_state(*helper).position + glm::vec3(0.0f, 0.0f, source.height * 0.5f);
		const sim::Impact impact{.kind = rpg::DamageKind::Magic, .strength = 0.0f, .extra_damage = source.flight_weapon.damage, .flight_look = source.effects.shot, .end_look = source.effects.shot_impact};
		const glm::vec3 way = *characters.find_middle(enemy) - start;
		for (int i = 0; i < shots; i++)
		{
			const auto get_error = [&] { return (random.next_float() * 2.0f - 1.0f) * spread * glm::length(way); };
			const glm::vec3 direction = way + glm::vec3(get_error(), get_error(), get_error());
			characters.shoot_from(sim::Characters::to_id(*helper), start, direction, source.flight_weapon.speed * (1.0f + 0.05f * float(i)), impact, explosion_radius, enemy);
		}
	}
	else if (name == "dragon burst")
	{
		// damage (2) and radius (3)
		for (const sim::CharacterId victim : characters.find_enemies(player, get(3))) characters.hit(player, victim, {.kind = rpg::DamageKind::Magic, .strength = 0.0f, .extra_damage = get_dragon_damage(get(2))});
		look = "DragonBurst";
	}
	else if (name == "dragon shield")
	{
		// seconds, mana for each of them, and how much it absorbs
		std::erase_if(hero.effects, [](const rpg::ActiveEffect& effect) { return effect.type == shield_effect; });
		hero.effects.push_back({.type = shield_effect, .value = get(3), .duration = get(1), .seconds = get(1), .source = "Dragon Shield"});
		own().shield_cost = get(2);
		add_lasting_effect({.name = shield_look, .carrier = Effect::Carrier::Character, .object = get_own_name()}, {});
	}
	else if (name == "dragon spirit")
	{
		// health for each second, and their number; the value is all of it
		std::erase_if(hero.effects, [](const rpg::ActiveEffect& effect) { return effect.type == "healing"; });
		hero.effects.push_back({.type = "healing", .value = get(1) * get(2), .duration = get(2), .seconds = get(2), .source = "Dragon Spirit"});
		look = "DragonSpirit_Cast";
	}
	else if (name == "dragon polymorph")
	{
		// seconds, and how many at once (3)
		if (enemy == sim::no_character || is_enemy_building()) return show_notice("There is nobody to cast it at.");
		if (transformations.size() >= std::size_t(std::max(get(3), 1.0f))) return show_notice("You can't change more enemies at the same time.");
		if (!transform_enemy(enemy, get(1), "ladybug_flying")) return;
		look = "Dragon_Polymorph_Cast";
	}
	else if (name == "dragon summon friend")
	{
		// level, seconds (3) and number
		if (!begin_summoning("wyvern", int(get(1)), get(3), std::size_t(std::max(get(4), 1.0f)))) return;
		look = "DragonSpirit_Summon_Cast";
	}
	rpg::use(hero, skill_data, name);
	constexpr float gesture_seconds = 1.2f;
	simulation->show_gesture(acting, "Skill_DragonBlast", gesture_seconds);
	simulation->turn_player(acting, std::atan2(aim.x, aim.y));
	if (!look.empty()) add_player_effect(look);
	std::string sound = "Skill_" + name + "_Cast";
	std::erase(sound, ' ');
	const char* const other_sound = name == "dragon burst" ? "DragonBurst" : name == "dragon shield" ? "Status_Shield_Enter" : name == "dragon summon friend" ? "DragonSpirit_Summon_Cast" : "";
	add_sound({.kind = Sound::Kind::Event, .name = sound, .other_name = other_sound, .object = get_own_name()});
}

void Game::set_breathing(bool breathes)
{
	// it sounds until it is told to stop
	if (std::exchange(own().is_breathing, breathes) != breathes) add_sound({.kind = Sound::Kind::Event, .name = breathes ? "PlayerDragon_DragonFirebreathStart" : "PlayerDragon_DragonFirebreathStop", .other_name = {}, .object = get_own_name()});
}

void Game::tick_dragon(const PlayerInput& input)
{
	update_dragon();
	if (!is_dragon(acting) || is_dead(acting) || !input.movement.attacks) set_breathing(false);
	if (!is_dragon(acting) || is_dead(acting)) return;
	rpg::Hero& hero = own_hero();
	const auto shield = std::ranges::find(hero.effects, std::string(shield_effect), &rpg::ActiveEffect::type);
	if (shield != hero.effects.end()) hero.mana -= cheats.has_free_skills ? 0.0f : own().shield_cost * sim::seconds_per_tick;
	const bool has_look = std::ranges::any_of(lasting_effects, [](const LastingEffect& lasting) { return lasting.effect.name == shield_look; });
	if (shield != hero.effects.end() && hero.mana <= 0.0f)
	{
		hero.mana = 0.0f;
		end_dragon_shield();
	}
	else if (shield == hero.effects.end() && has_look)
	{
		// its time was over
		std::erase_if(lasting_effects, [](const LastingEffect& lasting) { return lasting.effect.name == shield_look; });
		add_sound({.kind = Sound::Kind::Event, .name = "Status_Shield_Exit", .other_name = {}, .object = get_own_name()});
	}
	const world::Skill* const skill = skill_data.find(fire_skill);
	if (!input.movement.attacks || !skill || skill->levels.empty() || tick_count < own().next_fire_tick) return;
	const std::size_t level_index = std::size_t(std::clamp(rpg::get_skill_level(hero, fire_skill), 1, int(skill->levels.size())) - 1);
	const world::Skill::Level& fire = skill->levels[level_index];
	const float cost = cheats.has_free_skills ? 0.0f : float(fire.cost);
	if (hero.mana < cost) return set_breathing(false);
	set_breathing(true);
	hero.mana -= cost;
	// the parameters: speed, time between two of them, the size of the explosion (5), burning (10, 11) and the damage (12, 13)
	own().next_fire_tick = tick_count + uint64_t(std::max(fire.get(2), 0.1f) * float(sim::ticks_per_second));
	const sim::PlayerState& player = own_state();
	const glm::vec3 view(std::sin(player.yaw), std::cos(player.yaw), 0.0f);
	const glm::vec3 aim = glm::length(input.movement.aim) > 0.01f ? glm::normalize(input.movement.aim) : view;
	const float damage = get_dragon_damage(fire.get(12) + (fire.get(13) - fire.get(12)) * random.next_float());
	sim::Impact impact{.kind = rpg::DamageKind::Magic, .strength = 0.0f, .extra_damage = damage, .flight_look = "FireBall_Travel_Heavy", .end_look = "FireBall_Impact"};
	if (fire.get(10) > 0.0f && fire.get(11) > 0.0f) impact.condition = sim::Condition{.kind = sim::Condition::Kind::Burning, .seconds = fire.get(11), .value = damage * 0.1f, .chance = fire.get(10), .look = "Burning"};
	constexpr float usual_speed = 60.0f;
	simulation->get_characters()->shoot_from(sim::CharacterId(acting), find_mouth(aim), aim, usual_speed, impact, fire.get(5), simulation->get_characters()->find_focus(sim::CharacterId(acting), aim));
}
} // namespace game
