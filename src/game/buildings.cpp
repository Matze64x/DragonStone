// towers and the like, which dragons fight with
#include <algorithm>
#include <cmath>
#include <format>
#include <optional>
#include <string>
#include <utility>

#include "formats/text.hpp"
#include "game/game.hpp"
#include "world/buildings.hpp"

namespace game
{
bool Game::is_building_visible(const std::string& item_id) const
{
	const bool is_ruin = item_id.starts_with(world::ruin_start);
	const std::string name = is_ruin ? std::format("{}{}", world::building_start, item_id.substr(world::ruin_start.size())) : item_id;
	const auto record = character_records.find(name);
	if (record == character_records.end()) return !is_ruin;
	return record->second.is_on_stage.value_or(true) && record->second.is_dead == is_ruin;
}

void Game::update_buildings()
{
	visibility_version++;
	if (!level) return;
	for (const world::Item& item : level->items)
	{
		if (item.type == world::building_type) collision->set_solid("item/" + item.id, is_building_visible(item.id));
	}
}

void Game::destroy_building(const world::Character& building, glm::vec3 position)
{
	const std::string& name = building.name;
	// a wreck doesn't go on
	std::erase_if(item_moves, [&](const ItemMove& move) { return formats::to_lower(move.item) == formats::to_lower(name); });
	const std::string story_name = "BUILDING_" + name.substr(name.find_last_of('/') + 1);
	std::erase_if(later_events, [&](const LaterEvent& event)
	{
		const std::string* const building_name = event.name == "BuildingArrived" ? std::get_if<std::string>(&event.parameters.front()) : nullptr;
		return building_name && formats::to_lower(*building_name) == formats::to_lower(story_name);
	});
	update_buildings();
	add_effect({.name = building.building->end_look, .position = position});
	raise("BuildingDestroyed", {story_name});
}

void Game::set_building_on_stage(const std::string& name, bool is_on_stage)
{
	const std::string building = std::format("{}{}", world::building_start, name);
	character_records[building].is_on_stage = is_on_stage;
	update_character(building);
	if (simulation) update_buildings();
}

std::vector<std::size_t> Game::list_escorts() const
{
	std::vector<std::size_t> found;
	for (const std::string& name : escorts)
	{
		if (const std::optional<std::size_t> character = find_character(std::string(world::building_start) + name)) found.push_back(*character);
	}
	return found;
}

void Game::update_escorts()
{
	if (!simulation) return;
	sim::Characters& characters = *simulation->get_characters();
	const std::vector<std::size_t> wanted = list_escorts();
	for (std::size_t i = 0; i < characters.get_count(); i++)
	{
		if (characters.get_source(i).building) characters.set_summoned(i, std::ranges::contains(wanted, i));
	}
}

std::vector<Game::Waypoint> Game::list_waypoints() const
{
	std::vector<Waypoint> found;
	for (const ShownPath& path : shown_paths)
	{
		const float length = glm::distance(path.start, path.end);
		if (!is_here(path.level_directory) || length < 0.1f) continue;
		const glm::vec3 direction = (path.end - path.start) / length;
		// the next path begins with the last one
		for (float distance = 0.0f; distance < length; distance += path.spacing) found.push_back({.position = path.start + direction * distance, .direction = direction, .scenery = path.scenery});
	}
	return found;
}

void Game::tick_buildings()
{
	std::vector<glm::vec3> dragons;
	for (std::size_t i = 0; i < heroes.size(); i++)
	{
		if (is_dragon(i) && !is_dead(i)) dragons.push_back(simulation->get_player(i).position);
	}
	if (dragons.empty()) return;
	sim::Characters& characters = *simulation->get_characters();
	// adding characters changes the list
	const std::size_t count = characters.get_count();
	for (std::size_t i = 0; i < count; i++)
	{
		const std::optional<world::Building>& values = characters.get_source(i).building;
		const sim::CharacterState& state = characters.get_state(i);
		if (!values || values->spawned.empty() || state.is_dead || !state.is_on_stage) continue;
		// not all at the same time
		if ((tick_count + i * 7) % std::max<uint64_t>(uint64_t(values->spawn_interval * float(sim::ticks_per_second)), 1) != 0) continue;
		const world::Character building = characters.get_source(i);
		const glm::vec3 player = *std::ranges::min_element(dragons, {}, [&](glm::vec3 dragon) { return glm::distance(building.position, dragon); });
		if (glm::distance(building.position, player) > values->influence_range) continue;
		// saved games have all names in lower case
		const std::string start = formats::to_lower(building.name) + "/";
		int alive = 0;
		int total = 0;
		for (std::size_t j = 0; j < characters.get_count(); j++)
		{
			if (!formats::to_lower(characters.get_source(j).name).starts_with(start)) continue;
			total++;
			alive += !characters.get_state(j).is_dead && characters.get_state(j).is_on_stage;
		}
		// it doesn't go on forever
		constexpr int max_waves = 10;
		if (alive >= building.building->max_spawned || total >= building.building->max_spawned * max_waves) continue;
		const auto prototype = character_prototypes.find(building.building->spawned);
		if (prototype == character_prototypes.end()) continue;
		world::Character character = prototype->second;
		character.name = std::format("{}{}", start, ++created_count);
		character.level_directory = level_name;
		constexpr float margin = 3.0f;
		character.position = building.position + glm::vec3(0.0f, 0.0f, building.height + margin);
		const glm::vec2 way = glm::vec2(player - building.position);
		if (glm::length(way) > 0.1f) character.direction = glm::vec3(glm::normalize(way), 0.0f);
		equip(character);
		created_characters.insert(formats::to_lower(character.name));
		add_effect({.name = "Summon_Cast_A", .position = character.position});
		characters.add(std::move(character));
	}
}
} // namespace game
