// With several players, usual enemies are there several times: one copy for each player besides the first one. The story doesn't know the copies; what an enemy gives is divided among all of them.
#include <algorithm>
#include <cmath>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_set>
#include <variant>

#include "formats/text.hpp"
#include "game/game.hpp"
#include "world/buildings.hpp"

namespace game
{
namespace
{
// "<name of the first one>/copy/<number>", from 1 on
constexpr std::string_view copy_mark = "/copy/";
// so many players can play besides the first one
constexpr int max_copy_count = 3;

std::string make_copy_name(const std::string& name, int number)
{
	return std::format("{}{}{}", name, copy_mark, number);
}
} // namespace

std::unordered_set<std::string> find_story_characters(const formats::OsirisStory& story)
{
	std::unordered_set<std::string> names;
	const auto add = [&](const formats::OsirisStory::Value& value)
	{
		constexpr std::string_view start = "character_";
		constexpr std::string_view building = "building_";
		const std::string* const text = std::get_if<std::string>(&value);
		if (!text) return;
		const std::string name = formats::to_lower(*text);
		if (name.starts_with(start)) names.insert(name.substr(start.size()));
		if (name.starts_with(building)) names.insert(std::string(world::building_start) + name.substr(building.size()));
	};
	const auto add_calls = [&](const std::vector<formats::OsirisStory::Call>& calls)
	{
		for (const formats::OsirisStory::Call& call : calls)
		{
			for (const formats::OsirisStory::Parameter& parameter : call.parameters) add(parameter.value);
		}
	};
	for (const formats::OsirisStory::Node& node : story.nodes)
	{
		if (const formats::OsirisStory::Compare* const compare = std::get_if<formats::OsirisStory::Compare>(&node))
		{
			add(compare->left.value);
			add(compare->right.value);
		}
		const formats::OsirisStory::Rule* const rule = std::get_if<formats::OsirisStory::Rule>(&node);
		if (!rule) continue;
		add_calls(rule->calls);
		std::ranges::for_each(rule->variables, add);
	}
	for (const formats::OsirisStory::Adapter& adapter : story.adapters)
	{
		for (const formats::OsirisStory::Adapter::Column& column : adapter.columns) add(column.constant);
	}
	for (const formats::OsirisStory::Goal& goal : story.goals)
	{
		add_calls(goal.init_calls);
		add_calls(goal.exit_calls);
	}
	return names;
}

std::string Game::get_first_name(const std::string& name)
{
	const std::size_t mark = name.rfind(copy_mark);
	return name.substr(0, mark);
}

bool Game::is_copy(const std::string& name)
{
	return name.contains(copy_mark);
}

bool Game::is_usual_enemy(const world::Character& character) const
{
	const std::string name = formats::to_lower(character.name);
	// what the story lets appear isn't in the files of the levels
	const bool is_known = name.starts_with("encounter/") || (all_characters.contains(name) && !created_characters.contains(name));
	return is_known && !is_copy(name) && !character.building && character.dialog.empty() && character.combat.experience > 0 && !story_characters.contains(name);
}

std::optional<world::Character> Game::make_copy(const std::string& name) const
{
	if (!is_copy(name)) return std::nullopt;
	const std::string first = get_first_name(name);
	const auto source = all_characters.find(first);
	std::optional<world::Character> copy = source == all_characters.end() ? make_encounter_enemy(first) : std::optional(source->second);
	if (copy) copy->name = name;
	return copy;
}

bool Game::is_copy_needed(const std::string& name) const
{
	for (int i = 1; i <= max_copy_count && std::size_t(i) < heroes.size(); i++)
	{
		if (name == make_copy_name(get_first_name(name), i)) return true;
	}
	return false;
}

int Game::count_copies(const std::string& name) const
{
	const std::string first = get_first_name(name);
	int count = 1;
	for (int i = 1; i <= max_copy_count; i++) count += simulation->get_characters()->find_index(make_copy_name(first, i)).has_value();
	return count;
}

void Game::add_copies()
{
	if (heroes.size() < 2) return;
	sim::Characters& characters = *simulation->get_characters();
	const std::size_t first_count = characters.get_count();
	for (std::size_t i = 0; i < first_count; i++)
	{
		const sim::CharacterState& state = characters.get_state(i);
		if (!state.is_on_stage || state.is_dead || !characters.are_enemies(0, sim::Characters::to_id(i)) || !is_usual_enemy(characters.get_source(i))) continue;
		// adding others moves the state
		const std::string first = formats::to_lower(characters.get_source(i).name);
		const glm::vec3 position = state.position;
		for (int number = 1; number <= max_copy_count && std::size_t(number) < heroes.size(); number++)
		{
			const std::string name = make_copy_name(first, number);
			const auto known = character_records.find(name);
			if (characters.find_index(name) || (known != character_records.end() && known->second.is_dead)) continue;
			std::optional<world::Character> copy = make_copy(name);
			if (!copy) break;
			copy->position = find_place_around(position, copy->radius, number, first);
			if (copy->flies) copy->position.z = position.z;
			equip(*copy);
			characters.add(std::move(*copy));
		}
	}
}

void Game::fit_levels()
{
	// The strongest hero counts; the others are carried. Those who don't fight for the players all grow alike, so nothing changes between them.
	const int strongest = std::ranges::max(heroes, {}, &rpg::Hero::level).level;
	sim::Characters& characters = *simulation->get_characters();
	for (std::size_t i = 0; i < characters.get_count(); i++)
	{
		if (!characters.serves_players(sim::Characters::to_id(i))) characters.set_min_level(i, strongest);
	}
}

bool Game::comes_back(const world::Character& character) const
{
	const std::string name = formats::to_lower(character.name);
	if (!character.dialog.empty() || story_characters.contains(name)) return false;
	// something for the story still lies there
	const auto body = item_records.find(get_body_id(name));
	return body == item_records.end() || std::ranges::all_of(body->second.contents, [](const rpg::ItemStack& stack) { return stack.name.empty(); });
}

void Game::revive_enemies(const world::Level& new_level)
{
	const auto forget_body = [&](const std::string& name)
	{
		item_records.erase(get_body_id(name));
		for (Session& session : sessions) session.contents.erase(get_body_id(name));
	};
	for (const world::Character& character : new_level.characters)
	{
		const std::string name = formats::to_lower(character.name);
		if (const auto record = character_records.find(name); record != character_records.end() && record->second.is_dead && comes_back(character))
		{
			record->second.is_dead = false;
			forget_body(name);
		}
		// the copies are made again
		for (int i = 1; i <= max_copy_count; i++)
		{
			if (character_records.erase(make_copy_name(name, i)) > 0) forget_body(make_copy_name(name, i));
		}
	}
	for (const auto& [name, point] : triggers.encounter_points)
	{
		const auto record = encounters.find(name);
		if (record == encounters.end() || !record->second.choice || record->second.is_prevented || formats::to_lower(point.level_directory) != formats::to_lower(new_level.name)) continue;
		for (const std::string& enemy : list_encounter_enemies(name))
		{
			forget_body(enemy);
			for (int i = 1; i <= max_copy_count; i++) forget_body(make_copy_name(enemy, i));
		}
		// others may come this time
		repeat_encounter(name);
	}
}

void Game::strengthen_enemies()
{
	// Two players are more than twice as good as one, as enemies only fight with one of them at a time. The health makes up for that; a blow hurts as much as ever.
	constexpr float usual_health = 0.7f;
	// there are more of these already, but what hits all around hits all of them
	constexpr float health_with_copies = 0.15f;
	const float others = float(heroes.size() - 1);
	sim::Characters& characters = *simulation->get_characters();
	for (std::size_t i = 0; i < characters.get_count(); i++)
	{
		const bool is_enemy = others > 0.0f && characters.are_enemies(0, sim::Characters::to_id(i));
		characters.set_strength(i, !is_enemy ? 1.0f : 1.0f + others * (count_copies(formats::to_lower(characters.get_source(i).name)) > 1 ? health_with_copies : usual_health));
	}
}
} // namespace game
