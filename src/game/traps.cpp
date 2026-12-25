// what floor plates, buttons and the story set off
#include <algorithm>
#include <cstddef>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "game/game.hpp"

namespace game
{
void Game::tick_traps()
{
	constexpr glm::vec3 offset(0.0f, 0.0f, 0.5f);
	std::set<std::string> entered;
	for (const auto& [name, area] : triggers.areas)
	{
		if (area.trap.empty() || !is_here(area.level_directory)) continue;
		for (std::size_t i = 0; i < simulation->get_player_count(); i++)
		{
			if (!is_dead(i) && area.contains(simulation->get_player(i).position + offset)) entered.insert(name);
		}
	}
	for (const std::string& name : entered)
	{
		if (!entered_traps.contains(name)) trigger_trap(triggers.areas.at(name).trap);
	}
	entered_traps = std::move(entered);

	std::vector<TrapRun> due;
	std::erase_if(staging.trap_runs, [&](const TrapRun& run)
	{
		if (run.tick > tick_count) return false;
		due.push_back(run);
		return true;
	});
	for (const TrapRun& run : due)
	{
		// one of the others may just have broken it
		const auto trap = traps.find(run.trap);
		if (trap != traps.end() && run.step < trap->second.size() && !staging.broken_traps.contains(run.trap)) perform(trap->second[run.step]);
	}
}

void Game::trigger_trap(const std::string& name)
{
	if (staging.broken_traps.contains(name) || std::ranges::contains(staging.trap_runs, name, &TrapRun::trap)) return;
	begin_trap(name, 1);
}

void Game::begin_trap(const std::string& name, int stage)
{
	const auto trap = traps.find(name);
	if (trap == traps.end() || staging.broken_traps.contains(name)) return;
	for (std::size_t i = 0; i < trap->second.size(); i++)
	{
		const world::TrapStep& step = trap->second[i];
		// at least one tick later, or some would never end
		if (step.stage == stage) staging.trap_runs.push_back({.trap = name, .step = i, .tick = tick_count + 1 + uint64_t(step.delay * float(sim::ticks_per_second))});
	}
}

void Game::perform(const world::TrapStep& step)
{
	using Kind = world::TrapStep::Kind;
	switch (step.kind)
	{
		case Kind::UnlockDoor:
		case Kind::LockDoor: item_records[step.name].is_locked = step.kind == Kind::LockDoor; break;
		case Kind::OpenDoor:
		case Kind::CloseDoor:
		{
			const bool opens = step.kind == Kind::OpenDoor;
			const auto door = std::ranges::find(level->items, step.name, &world::Item::id);
			if (door != level->items.end() && item_records[step.name].is_open != opens) add_item_sound(door->prototype, opens ? "opening" : "closing", door->id);
			set_door_open(step.name, opens);
			break;
		}
		case Kind::Shoot:
		{
			const world::Point* const point = find_point(step.name);
			// some go on while the players are elsewhere
			if (!point || !is_here(point->level_directory)) break;
			constexpr const char* flight_look = "FireBall_Travel_Low";
			constexpr const char* end_look = "FireBall_Impact_Small";
			simulation->get_characters()->shoot_trap(point->position, point->view, step.speed, step.damage, flight_look, end_look);
			break;
		}
		case Kind::Harm:
			for (std::size_t i = 0; i < std::min(simulation->get_player_count(), burns.size()); i++)
			{
				if (step.seconds > 0.0f) burns[i] = {.damage = step.damage / step.seconds, .end_tick = tick_count + uint64_t(step.seconds * float(sim::ticks_per_second)), .look = step.name == "burning" ? "Burning" : step.name == "poisoned" ? "Poisoned" : step.name == "bleeding" ? "Bleeding" : ""};
			}
			break;
		case Kind::Run: begin_trap(step.name, step.next_stage); break;
		case Kind::Break:
			staging.broken_traps.insert(step.name);
			std::erase_if(staging.trap_runs, [&](const TrapRun& run) { return run.trap == step.name; });
			break;
	}
}
} // namespace game
