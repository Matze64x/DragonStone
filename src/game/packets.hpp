#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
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
		// of the last input of this player that was used, so that its machine knows which ones are still on their way
		uint32_t last_number = 0;
	};
	// in the order of the heroes
	std::vector<Seat> seats;
};

// each player numbers its own
std::vector<std::byte> write_input(uint32_t number, const PlayerInput& input);
std::pair<uint32_t, PlayerInput> read_input(std::span<const std::byte> data);
std::vector<std::byte> write_tick(const Tick& tick);
Tick read_tick(std::span<const std::byte> data);
std::vector<std::byte> write_hero(const rpg::Hero& hero);
rpg::Hero read_hero(std::span<const std::byte> data);
std::vector<std::byte> write_snapshot(const Snapshot& snapshot);
Snapshot read_snapshot(std::span<const std::byte> data);
} // namespace game
