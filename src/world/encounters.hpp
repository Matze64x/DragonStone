#pragma once

#include <string>
#include <unordered_map>
#include <vector>

#include "formats/game_files.hpp"
#include "world/characters.hpp"
#include "world/episode.hpp"

namespace world
{
// some of those that belong to a group of enemies
struct EncounterMember
{
	// what kind of character they are, in lower case
	std::string prototype;
	std::string title;
	std::string script;
	int count = 1;
	int level = 1;
	// factors for what is usual at the level
	float experience = 1.0f;
	float damage = 1.0f;
	float health = 1.0f;
	// in percent
	float melee_protection = 0.0f;
	float ranged_protection = 0.0f;
	float magic_protection = 0.0f;
	// whether others come when they are dead
	bool returns = false;
};

struct Encounter
{
	// how often it is chosen compared with the others
	float frequency = 1.0f;
	std::vector<EncounterMember> members;
};

// The groups that can appear at the points of each zone, by its name in lower case. See docs/formats/encounters.md.
std::unordered_map<std::string, std::vector<Encounter>> load_encounters(const formats::GameFiles& files, Episode episode);

// The character without a name and a place. The prototype only tells its looks and how it fights, its strength comes from the level.
Character make_encounter_character(const Character& prototype, const EncounterMember& member);
} // namespace world
