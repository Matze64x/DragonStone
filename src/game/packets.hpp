#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "game/game.hpp"
#include "game/records.hpp"

// What machines that play together send to each other. Reading throws a FormatError if something isn't valid, but whether it makes sense is up to the Game.
namespace game
{
// what happens in a tick
struct Tick
{
	// of a player whose input it is
	struct Seat
	{
		PlayerInput input;
		// How many inputs of this player have been used so far, so that its machine knows which ones are still on their way.
		uint32_t used_count = 0;
	};
	// in the order of the heroes
	std::vector<Seat> seats;
};

std::vector<std::byte> write_input(const PlayerInput& input);
PlayerInput read_input(std::span<const std::byte> data);
std::vector<std::byte> write_tick(const Tick& tick);
Tick read_tick(std::span<const std::byte> data);
std::vector<std::byte> write_hero(const rpg::Hero& hero);
rpg::Hero read_hero(std::span<const std::byte> data);
std::vector<std::byte> write_snapshot(const Snapshot& snapshot);
Snapshot read_snapshot(std::span<const std::byte> data);
} // namespace game
