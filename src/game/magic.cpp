// skills that change who is there and on which side: summoning, polymorph, charm and hiding
#include <algorithm>
#include <cmath>
#include <format>
#include <utility>

#include "formats/text.hpp"
#include "game/game.hpp"

namespace game
{
namespace
{
// the prototypes for all levels begin with this
constexpr const char* summoned_start = "summoned_";
constexpr const char* small_form = "ladybug_crawling";

glm::vec3 to_direction(float yaw)
{
	return {std::sin(yaw), std::cos(yaw), 0.0f};
}
} // namespace

bool Game::begin_summoning(const std::string& creature, int creature_level, float seconds, std::size_t max_count)
{
	auto prototype = character_prototypes.end();
	// not all levels exist
	for (int i = creature_level; i > 0 && prototype == character_prototypes.end(); i--) prototype = character_prototypes.find(std::format("{}{}_lvl_{}", summoned_start, creature, i));
	if (prototype == character_prototypes.end()) return false;
	sim::Characters& characters = *simulation->get_characters();
	float more_power = 0.0f;
	if (const world::Skill::Level* const mastery = is_dragon(acting) ? nullptr : rpg::find_skill_level(own_hero(), skill_data, "summon mastery"))
	{
		more_power = mastery->get(1) / 100.0f;
		max_count = std::size_t(std::max(mastery->get(2), 1.0f));
	}
	std::erase_if(summons, [&](const Summon& summon)
	{
		const std::optional<std::size_t> index = find_character(summon.name);
		return !index || characters.get_state(*index).is_dead;
	});
	// the oldest ones make room
	while (summons.size() >= max_count) dismiss(summons.front());

	const sim::PlayerState& player = own_state();
	world::Character character = prototype->second;
	character.name = std::format("{}_created_{}", character.prototype, ++created_count);
	character.level_directory = level_name;
	character.direction = to_direction(player.yaw);
	// in front, unless there is a wall
	const float distance = is_dragon(acting) ? 8.0f : 2.0f;
	const glm::vec3 chest = player.position + glm::vec3(0.0f, 0.0f, 1.0f);
	const float free_distance = collision->cast_sphere(chest, std::min(character.radius, 0.5f), character.direction, distance).value_or(distance);
	character.position = player.position + character.direction * std::max(free_distance - 0.2f, 0.0f);
	world::CombatValues& combat = character.combat;
	combat.extra_health_percent += more_power * 100.0f;
	for (int* const damage : {&combat.min_melee_damage, &combat.max_melee_damage, &combat.min_ranged_damage, &combat.max_ranged_damage, &combat.min_magic_damage, &combat.max_magic_damage}) *damage = int(std::lround(float(*damage) * (1.0f + more_power)));
	equip(character);
	const std::string name = formats::to_lower(character.name);
	created_characters.insert(name);
	add_effect({.name = creature == "ghost" ? "Summon_Cast_B" : creature == "undead" ? "Summon_Cast_C" : "Summon_Cast_A", .position = character.position, .yaw = player.yaw});
	add_sound({.kind = Sound::Kind::Event, .name = "Skill_SummonCreature_Cast", .other_name = {}, .object = name});
	characters.add(std::move(character));
	summons.push_back({.name = name, .end_tick = tick_count + uint64_t(seconds * float(sim::ticks_per_second))});
	return true;
}

void Game::dismiss(const Summon& summon)
{
	const std::string name = summon.name;
	std::erase_if(summons, [&](const Summon& other) { return other.name == name; });
	const std::optional<std::size_t> index = find_character(name);
	if (!index) return;
	sim::Characters& characters = *simulation->get_characters();
	if (!characters.get_state(*index).is_dead) add_effect({.name = "Unsummon_Cast_A", .position = characters.get_state(*index).position});
	characters.set_on_stage(*index, false);
	created_characters.erase(name);
}

bool Game::transform_enemy(sim::CharacterId enemy, float seconds, const std::string& form_name)
{
	const auto prototype = character_prototypes.find(form_name);
	if (prototype == character_prototypes.end()) return false;
	sim::Characters& characters = *simulation->get_characters();
	const std::size_t index = std::size_t(enemy - sim::first_character_id);
	const sim::CharacterState& state = characters.get_state(index);
	world::Character form = prototype->second;
	form.name = std::format("{}_created_{}", form.prototype, ++created_count);
	form.level_directory = level_name;
	form.position = state.position;
	form.direction = to_direction(state.yaw);
	const std::string name = formats::to_lower(form.name);
	characters.set_on_stage(index, false);
	const std::size_t added = characters.add(std::move(form));
	characters.set_can_be_attacked(added, false);
	add_effect({.name = "Polymorph_Impact", .position = characters.get_state(added).position});
	transformations.push_back({.character = index, .form = added, .end_tick = tick_count + uint64_t(seconds * float(sim::ticks_per_second))});
	return true;
}

void Game::tick_magic()
{
	sim::Characters& characters = *simulation->get_characters();
	for (std::size_t i = 0; i < summons.size();)
	{
		const Summon summon = summons[i];
		const std::optional<std::size_t> index = find_character(summon.name);
		// what is dead lies there for its time as well
		if (!index || tick_count >= summon.end_tick) dismiss(summon);
		else i++;
	}
	std::erase_if(transformations, [&](const Transformation& transformation)
	{
		if (tick_count < transformation.end_tick) return false;
		const sim::CharacterState form = characters.get_state(transformation.form);
		characters.set_on_stage(transformation.form, false);
		characters.teleport(transformation.character, form.position, form.yaw);
		characters.set_on_stage(transformation.character, true);
		add_effect({.name = "Polymorph_Impact", .position = form.position});
		return true;
	});
}

void Game::tick_hiding()
{
	rpg::Hero& hero = own_hero();
	const auto hiding = std::ranges::find(hero.effects, std::string(hiding_effect), &rpg::ActiveEffect::type);
	if (hiding != hero.effects.end())
	{
		// the value is what it costs in a second
		hero.mana -= hiding->value * sim::seconds_per_tick;
		if (hero.mana <= 0.0f || is_dead(acting))
		{
			hero.mana = std::max(hero.mana, 0.0f);
			hero.effects.erase(hiding);
		}
	}
	const bool hides = std::ranges::contains(hero.effects, std::string(hiding_effect), &rpg::ActiveEffect::type);
	if (std::exchange(own().was_hidden, hides) && !hides) add_player_effect("Invisibility_Ending");
	simulation->set_hidden(acting, hides);
}

void Game::end_hiding()
{
	std::erase_if(own_hero().effects, [](const rpg::ActiveEffect& effect) { return effect.type == hiding_effect; });
}

bool Game::cast_at_enemy(const std::string& name, const world::Skill::Level& learned)
{
	sim::Characters& characters = *simulation->get_characters();
	const sim::CharacterId enemy = characters.can_be_shot(own().cast_target) ? own().cast_target : characters.find_focus(sim::CharacterId(acting), own().cast_aim);
	if (enemy == sim::no_character)
	{
		show_notice("There is nobody to cast it at.");
		return false;
	}
	const auto is_too_strong = [&](float max_level)
	{
		if (float(characters.find_fighter(enemy)->level) <= max_level) return false;
		show_notice("This enemy is too strong for it.");
		return true;
	};
	if (name == "blind")
	{
		if (is_too_strong(learned.get(1))) return false;
		characters.add_condition(sim::CharacterId(acting), enemy, {.kind = sim::Condition::Kind::Stunned, .seconds = learned.get(2), .look = "Blind"});
	}
	else if (name == "charm")
	{
		if (is_too_strong(learned.get(2))) return false;
		characters.charm(enemy, learned.get(3), std::size_t(std::max(learned.get(1), 1.0f)));
	}
	else if (name == "polymorph")
	{
		if (transformations.size() >= std::size_t(std::max(learned.get(3), 1.0f)))
		{
			show_notice("You can't change more enemies at the same time.");
			return false;
		}
		return transform_enemy(enemy, learned.get(1), small_form);
	}
	return true;
}
} // namespace game
