#pragma once

#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "formats/game_files.hpp"
#include "world/episode.hpp"

namespace world
{
// One thing that a trap does.
struct TrapStep
{
	enum class Kind
	{
		UnlockDoor,
		LockDoor,
		OpenDoor,
		CloseDoor,
		// something flies away from the point with this name
		Shoot,
		// Whoever set it off is hurt for a while. The name tells how, such as "poisoned".
		Harm,
		// begins with a stage of a trap, often its own one
		Run,
		// a trap ends, and doesn't work anymore
		Break
	};

	// it belongs to
	int stage = 1;
	Kind kind = Kind::Run;
	// of a door, a point or a trap, in lower case
	std::string name;
	// after the stage has begun, in seconds
	float delay = 0.0f;
	float damage = 0.0f;
	// in meters per second
	float speed = 0.0f;
	// how long it hurts
	float seconds = 0.0f;
	int next_stage = 1;
};
using Trap = std::vector<TrapStep>;
// by their names in lower case
using Traps = std::unordered_map<std::string, Trap>;

// Leaves out what isn't valid.
Traps parse_traps(std::string_view text);
Traps load_traps(const formats::GameFiles& files, Episode episode);
} // namespace world
