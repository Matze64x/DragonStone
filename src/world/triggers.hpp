#pragma once

#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include <glm/glm.hpp>

#include "formats/game_files.hpp"
#include "formats/xml_document.hpp"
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
	// that a camera looks at, or something flies to from there, of length 1
	glm::vec3 view{1.0f, 0.0f, 0.0f};
	// a new player begins there
	bool is_beginning = false;
};

// A part of a level where something happens to those who enter it.
struct Area
{
	enum class Kind
	{
		// the story decides
		Story,
		// hurts those in it
		Damage,
		// characters aren't let in
		Repel,
		// the game is saved
		Checkpoint,
		// sounds, effects, traps and groups of enemies
		Other
	};

	std::string level_directory;
	Kind kind = Kind::Story;
	// around it, as seen from above
	std::vector<glm::vec2> corners;
	float bottom = 0.0f;
	float top = 0.0f;
	// for those that hurt: how much in a second, and for how long after one has left
	float damage = 0.0f;
	float burn_seconds = 0.0f;
	// that a player who enters it sets off, in lower case; empty for most
	std::string trap;

	bool contains(glm::vec3 position) const;
};

// a ball in which nobody can be a dragon
struct DragonZone
{
	std::string level_directory;
	glm::vec3 position{0.0f};
	float radius = 0.0f;
};

// where a group of enemies appears
struct EncounterPoint
{
	std::string level_directory;
	glm::vec3 position{0.0f};
	// that tells which groups, in lower case
	std::string zone;
};

// all of an episode, by their names in lower case
struct Triggers
{
	std::unordered_map<std::string, DragonZone> dragon_zones;
	std::unordered_map<std::string, Point> points;
	std::unordered_map<std::string, Area> areas;
	std::unordered_map<std::string, EncounterPoint> encounter_points;
};

// that of a trigger; nullopt if it has none
std::optional<Area> read_area(const formats::XmlElement& contents);
Triggers load_triggers(const formats::GameFiles& files, Episode episode);
} // namespace world
