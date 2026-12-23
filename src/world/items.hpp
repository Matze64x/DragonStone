#pragma once

#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <glm/glm.hpp>

#include "formats/game_files.hpp"
#include "world/episode.hpp"

namespace world
{
// A place that has a name, where characters are put.
struct Point
{
	std::string level_directory;
	glm::vec3 position{0.0f};
	// that one looks at from there, of length 1
	glm::vec3 direction{0.0f, 1.0f, 0.0f};
};

// all of an episode, by name
std::unordered_map<std::string, Point> load_points(const formats::GameFiles& files, Episode episode);

// Places that characters visit one after the other.
struct Path
{
	struct Waypoint
	{
		std::string name;
		glm::vec3 position{0.0f};
	};

	std::string level_directory;
	std::vector<Waypoint> waypoints;
};

// all of an episode, by name
std::unordered_map<std::string, Path> load_paths(const formats::GameFiles& files, Episode episode);

// A thing in a level that one can do something with.
struct Item
{
	std::string name;
	// what kind of item it is
	std::string prototype;
	// such as "Door", "Container" or "Consumable"
	std::string type;
	// for the player; may be empty
	std::string title;
	// may be empty, if the item can't be seen
	std::string model_file;
	glm::mat4 transform{1.0f};
	// the name of the point that a door leads to; empty for doors that only open
	std::string destination;
	bool is_locked = false;
};

// Those that are in a level at the beginning; the problems get what is missing.
std::vector<Item> load_items(const formats::GameFiles& files, Episode episode, std::string_view level_directory, std::vector<std::string>& problems);
} // namespace world
