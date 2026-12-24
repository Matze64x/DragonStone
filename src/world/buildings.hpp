#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "formats/game_files.hpp"
#include "world/characters.hpp"
#include "world/episode.hpp"
#include "world/items.hpp"

namespace world
{
// what the names of the characters begin with, and the ids of the items before and after the end of a building; the rest is the same but for capitals
constexpr std::string_view building_start = "building/";
constexpr std::string_view ruin_start = "ruin/";
// the type of both items
constexpr const char* building_type = "Building";
// the parts of their models that turn: to the side, and up and down
constexpr const char* turning_node = "Dummy_Rotate_Hor";
constexpr const char* pitching_node = "Dummy_Rotate_Ver";

struct Buildings
{
	// Those that fight and can be destroyed. Their size isn't known yet.
	std::vector<Character> characters;
	// what they look like: for each character two items, itself and its ruin
	std::vector<Item> items;
};

// the towers, huts and the like that dragons fight with, as they are in a level at the beginning; the problems get what is missing
Buildings load_buildings(const formats::GameFiles& files, Episode episode, std::string_view level_directory, std::vector<std::string>& problems);
} // namespace world
