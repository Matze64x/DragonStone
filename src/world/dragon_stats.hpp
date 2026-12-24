#pragma once

#include <vector>

#include "formats/game_files.hpp"
#include "world/episode.hpp"

namespace world
{
// what a hero has as a dragon instead of the own values, for a level
struct DragonStats
{
	int level = 1;
	// for health and mana, like the stats of heroes
	int vitality = 1;
	int spirit = 1;
	// in a second
	float mana_regeneration = 0.0f;
	// in percent: how much more damage it does, and how much less it takes
	float offence = 0.0f;
	float defence = 0.0f;
};

// for all levels, from the lowest to the highest
std::vector<DragonStats> load_dragon_stats(const formats::GameFiles& files, Episode episode);
} // namespace world
