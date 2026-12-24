#pragma once

#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace formats
{
// What the original knows about its map, see docs/formats/maps.md.
struct MapMarker
{
	std::string name;
	std::string region;
	std::string part;
	float x = 0.0f;
	float y = 0.0f;
	// only the story shows it; the others are found by going there
	bool belongs_to_story = false;
	bool is_known = false;
	// such as "Entrance" or "Quest_A", which its picture is named after
	std::string kind;
	std::string title;
};

// The contents of the saved game that every new one begins with (init_savegame.dsg). Throws a FormatError if the data isn't valid, like the following.
std::vector<std::byte> unpack_initial_save(std::span<const std::byte> file);
// out of these contents
std::vector<MapMarker> read_map_markers(std::span<const std::byte> contents);
} // namespace formats
