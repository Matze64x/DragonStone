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

// all of an episode, by their names in lower case
std::unordered_map<std::string, Path> load_paths(const formats::GameFiles& files, Episode episode);

// A thing in a level that one can do something with.
struct Item
{
	std::string name;
	// In lower case. Different for all items of an episode: the name if the story knows it, otherwise with the level, as others have the same names in several levels.
	std::string id;
	bool belongs_to_story = false;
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
	// Whoever takes it, or something out of it, steals it from this one. Only the story knows who that is; may be empty.
	std::string owner;
	// What fits this lock, or the lock that this key fits, in lower case. Empty for most.
	std::string key;
	// of the lock, for those who can pick it; 0 if nobody can
	int lock_level = 0;
	// that whoever uses it sets off, in lower case; empty for most
	std::string trap;
	bool can_pick_up = false;
	bool can_be_used = false;
	// although it is in the way
	bool can_walk_through = false;
	// what is in it, for containers: the names of a treasure and an inventory; may be empty
	std::string treasure;
	std::string inventory;
	// The model that is played when it is destroyed; empty if it can't be.
	std::string debris_file;
	// a model of it in pieces, with a node for each; may be empty
	std::string pieces_file;
};

// what matters about an item wherever it is, all in lower case
struct ItemKind
{
	std::string prototype;
	// see Item::key
	std::string key;
};
// something that leads elsewhere
struct Entrance
{
	// see Item::id
	std::string door;
	std::string title;
	std::string level_directory;
	glm::vec3 position{0.0f};
};
struct KnownItems
{
	// of the items that the story knows and of all keys, by their ids
	std::unordered_map<std::string, ItemKind> kinds;
	// of all levels; only those with a title of their own
	std::vector<Entrance> entrances;
};
KnownItems load_known_items(const formats::GameFiles& files, Episode episode);
// Those that are in a level at the beginning; the problems get what is missing.
std::vector<Item> load_items(const formats::GameFiles& files, Episode episode, std::string_view level_directory, std::vector<std::string>& problems);
} // namespace world
