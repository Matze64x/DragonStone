#pragma once

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <glm/glm.hpp>

#include "formats/game_files.hpp"
#include "world/episode.hpp"
#include "world/items.hpp"

namespace world
{
// A drawn map of a level.
struct Map
{
	// There is one small picture, and large ones for rows and columns: "BV_RegionMap_512" and "BV_RegionMap_A_0" to "BV_RegionMap_J_9".
	std::string name;
	// in each direction; the small one is enough if it is 1
	int part_count = 1;
	// north isn't always above: how one meter to the east is drawn, as a part of the map's size
	glm::vec2 east{0.0f};
	glm::vec2 origin{0.0f};

	// from 0 to 1, from the upper left corner
	glm::vec2 find_place(glm::vec2 position) const { return origin + turn(position); }
	// of a direction in the level, not of length 1
	glm::vec2 turn(glm::vec2 direction) const { return glm::vec2(east.x * direction.x + east.y * direction.y, east.y * direction.x - east.x * direction.y); }
	std::string get_part_name(int row, int column) const;
};

// Something that is drawn on it.
struct Marker
{
	// in lower case
	std::string name;
	std::string level_directory;
	glm::vec2 position{0.0f};
	// such as "Entrance", which its picture is named after
	std::string kind;
	std::string title;
	// only the story shows it; the others are found by going there
	bool belongs_to_story = false;
	bool is_known = false;
};

// where players can travel to from the others
struct Shrine
{
	// of what one uses there, in lower case
	std::string item;
	std::string title;
	// where one arrives
	std::string point;
	// that shows it on the map; it is known when that is
	std::string marker;
};

struct MapData
{
	// by level, in lower case
	std::unordered_map<std::string, Map> maps;
	std::vector<Marker> markers;
	std::vector<Shrine> shrines;

	const Map* find_map(std::string_view level_directory) const;
	const Marker* find_marker(std::string_view name) const;
	// Adds a marker for each that is on a map, which nobody knows yet. Those that the map has already are left out.
	void add_entrances(std::span<const Entrance> entrances);
};

// two places on the map, in its pixels, and where these are in the level; nullopt if they don't tell enough
std::optional<Map> make_map(std::string name, float size, const glm::vec2 (&places)[2], const glm::vec2 (&positions)[2]);
// what the marker of a door is called
std::string get_marker_name(std::string_view door);
// All of an episode. What isn't valid is left out.
MapData load_map_data(const formats::GameFiles& files, Episode episode);
} // namespace world
