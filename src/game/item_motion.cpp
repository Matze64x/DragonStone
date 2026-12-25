// doors, levers, elevators and other things that move
#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "game/game.hpp"
#include "world/buildings.hpp"

namespace game
{
void Game::play_animation(const std::string& item, const std::string& animation)
{
	ItemRecord& record = item_records[item];
	record.animation = animation;
	record.animation_tick = tick_count;
}

std::optional<Game::ItemMotion> Game::find_motion(std::size_t item) const
{
	if (!level || item >= level->items.size()) return std::nullopt;
	const auto record = item_records.find(level->items[item].id);
	if (record == item_records.end()) return std::nullopt;
	if (!record->second.animation.empty()) return ItemMotion{.name = record->second.animation, .seconds = float(tick_count - std::min(record->second.animation_tick, tick_count)) * sim::seconds_per_tick};
	// from older saved games
	constexpr float long_ago = 1.0e6f;
	return record->second.is_open ? std::optional(ItemMotion{.name = "opening", .seconds = long_ago}) : std::nullopt;
}

void Game::set_door_open(const std::string& item, bool is_open)
{
	ItemRecord& record = item_records[item];
	if (record.is_open != is_open) play_animation(item, is_open ? "opening" : "closing");
	record.is_open = is_open;
	visibility_version++;
	if (collision) collision->set_solid("item/" + item, !is_open);
}

void Game::move_item(const std::string& item, glm::vec3 way, int depth)
{
	// the story may link things in a circle
	constexpr int max_depth = 4;
	constexpr float passenger_distance = 6.0f;
	const auto source = std::ranges::find(level->items, item, &world::Item::id);
	if (source == level->items.end() || depth > max_depth) return;
	const std::string body = "item/" + item;
	const auto passenger = passengers.find(item);
	const glm::vec3 position(get_item_transform(*source)[3]);
	// everybody first, as they don't stand on it anymore afterwards
	for (std::size_t i = 0; i < simulation->get_player_count() && depth == 0; i++)
	{
		const sim::PlayerState& player = simulation->get_player(i);
		if (!player.is_dragon && collision->is_standing_on(body, player.position)) simulation->carry_player(i, way);
	}
	sim::Characters& characters = *simulation->get_characters();
	for (std::size_t i = 0; i < characters.get_count() && depth == 0; i++)
	{
		const sim::CharacterState& state = characters.get_state(i);
		if (!state.is_on_stage || characters.get_source(i).building || glm::distance(state.position, position) > 30.0f) continue;
		const bool is_passenger = passenger != passengers.end() && find_character(passenger->second) == i && glm::distance(state.position, position) < passenger_distance;
		if (is_passenger || collision->is_standing_on(body, state.position)) characters.teleport(i, state.position + way, state.yaw);
	}
	if (item.starts_with(world::building_start))
	{
		// it is a character as well, and may have a crew
		if (const std::optional<std::size_t> building = characters.find_index(item)) characters.shift(*building, way);
		const auto crew = crews.find(item.substr(std::string_view(world::building_start).size()));
		// its ruin has to be where it ends
		move_item(std::string(world::ruin_start) + item.substr(std::string_view(world::building_start).size()), way, depth + 1);
		if (const std::optional<std::size_t> member = crew == crews.end() ? std::nullopt : find_character(crew->second)) characters.shift(*member, way);
	}
	collision->move(body, way);
	item_records[item].position = position + way;
	for (const auto& [linked, parent] : item_links)
	{
		if (parent == item) move_item(linked, way, depth + 1);
	}
}

void Game::tick_item_moves()
{
	if (item_moves.empty()) return;
	std::erase_if(item_moves, [&](const ItemMove& move)
	{
		const auto item = std::ranges::find(level->items, move.item, &world::Item::id);
		if (item == level->items.end())
		{
			// nobody is there to see it
			if (move.vanishes) item_records[move.item].is_on_stage = false;
			else item_records[move.item].position = move.end;
			return true;
		}
		const float seconds = float(tick_count - std::min(move.tick, tick_count)) * sim::seconds_per_tick;
		const float part = move.seconds > 0.0f ? std::min(seconds / move.seconds, 1.0f) : 1.0f;
		const float shown_part = move.is_smooth ? 0.5f - 0.5f * std::cos(part * std::numbers::pi_v<float>) : part;
		const glm::vec3 way = glm::mix(move.start, move.end, shown_part) - glm::vec3(get_item_transform(*item)[3]);
		if (glm::length(way) > 0.0f) move_item(move.item, way);
		if (part < 1.0f) return false;
		if (move.vanishes)
		{
			// it is where it was if it ever comes back
			move_item(move.item, move.start - glm::vec3(get_item_transform(*item)[3]));
			item_records[move.item].is_on_stage = false;
			collision->set_solid("item/" + move.item, false);
			visibility_version++;
		}
		return true;
	});
	// everything gets its final place
	if (item_moves.empty()) visibility_version++;
}

void Game::vanish_item(const std::string& name, float seconds)
{
	const auto item = level ? std::ranges::find(level->items, name, &world::Item::id) : std::vector<world::Item>::const_iterator();
	const std::size_t index = level ? std::size_t(item - level->items.begin()) : 0;
	if (!level || item == level->items.end() || !level->item_models[index])
	{
		item_records[name].is_on_stage = false;
		visibility_version++;
		return;
	}
	// it sinks into the ground
	const model::Model& model = level->models[*level->item_models[index]];
	const model::Bounds bounds = model::find_bounds(model, model.place_nodes(model.get_poses()));
	const glm::mat4 transform = get_item_transform(*item);
	const glm::vec3 size = bounds.max - bounds.min;
	const float height = std::abs(transform[0].z) * size.x + std::abs(transform[1].z) * size.y + std::abs(transform[2].z) * size.z;
	const glm::vec3 start(transform[3]);
	std::erase_if(item_moves, [&](const ItemMove& move) { return move.item == name; });
	item_moves.push_back({.item = name, .start = start, .end = start - glm::vec3(0.0f, 0.0f, height + 0.2f), .tick = tick_count, .seconds = std::clamp(seconds, 0.0f, 10.0f), .vanishes = true});
	// nobody goes down with it
	collision->set_solid("item/" + name, false);
}

void Game::restore_item_places()
{
	ladders.clear();
	for (const world::Item& item : level->items)
	{
		if (item.type == "Ladder")
		{
			if (const auto span = measure_ladder(item)) ladders.emplace(std::size_t(&item - level->items.data()), *span);
		}
		const auto record = item_records.find(item.id);
		if (record != item_records.end() && record->second.position) collision->move("item/" + item.id, *record->second.position - glm::vec3(item.transform[3]));
	}
}

std::optional<std::pair<glm::vec3, glm::vec3>> Game::measure_ladder(const world::Item& ladder) const
{
	const std::size_t index = std::size_t(&ladder - level->items.data());
	if (index >= level->item_models.size() || !level->item_models[index]) return std::nullopt;
	const model::Model& model = level->models[*level->item_models[index]];
	const model::Bounds bounds = model::find_bounds(model, model.place_nodes(model.get_poses()));
	const glm::mat4 transform = get_item_transform(ladder);
	const glm::vec2 middle = glm::vec2(bounds.min + bounds.max) / 2.0f;
	return std::pair(glm::vec3(transform * glm::vec4(middle, bounds.min.z, 1.0f)), glm::vec3(transform * glm::vec4(middle, bounds.max.z, 1.0f)));
}

void Game::climb(const world::Item& ladder)
{
	const auto span = ladders.find(std::size_t(&ladder - level->items.data()));
	if (span == ladders.end()) return;
	const auto [low, high] = span->second;
	const bool goes_up = simulation->get_player(0).position.z < (low.z + high.z) / 2.0f;
	const glm::vec3 end = goes_up ? high : low;
	// wherever there is ground near its end, on any side
	constexpr float height = 1.6f;
	constexpr float depth = 3.0f;
	std::optional<glm::vec3> best;
	float best_error = depth;
	for (const float distance : {0.7f, 1.1f, 1.5f})
	{
		for (int i = 0; i < 8; i++)
		{
			const float angle = float(i) * std::numbers::pi_v<float> / 4.0f;
			const glm::vec3 place = end + glm::vec3(std::sin(angle), std::cos(angle), 0.0f) * distance;
			const std::optional<float> ground = collision->cast_ray(place + glm::vec3(0.0f, 0.0f, height), glm::vec3(0.0f, 0.0f, -1.0f), height + depth);
			if (!ground) continue;
			const float error = std::abs(*ground - height);
			// there has to be room for somebody
			const glm::vec3 feet = place + glm::vec3(0.0f, 0.0f, height - *ground + 0.05f);
			if (error >= best_error - 0.05f || collision->cast_sphere(feet + glm::vec3(0.0f, 0.0f, 0.5f), 0.3f, glm::vec3(0.0f, 0.0f, 1.0f), 1.0f)) continue;
			best = feet;
			best_error = error;
		}
	}
	if (!best) return show_notice("This ladder leads nowhere.");
	constexpr float seconds = 0.6f;
	fade = {.start = 1.0f, .end = 0.0f, .tick = tick_count, .seconds = seconds};
	simulation->move_player(0, *best, simulation->get_player(0).yaw);
	add_item_sound(ladder.prototype, "opening", ladder.id);
}
} // namespace game
