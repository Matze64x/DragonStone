#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "formats/game_files.hpp"
#include "world/episode.hpp"

namespace world
{
// something that players and other characters can learn, in several levels
struct Skill
{
	struct Level
	{
		// for the player
		std::string description;
		// in mana; 0 for what always works
		int cost = 0;
		// in seconds
		float cooldown = 0.0f;
		// of the hero
		int required_level = 0;
		// What they mean is different for each skill. The descriptions in the game's files tell it.
		std::vector<float> parameters;

		// counts from 1, as in the files; 0 if there is no such one
		float get(std::size_t number) const { return number >= 1 && number <= parameters.size() ? parameters[number - 1] : 0.0f; }
	};
	// in the players' window
	struct Place
	{
		int column = 0;
		// a group of similar ones, from below
		int row = 0;
	};

	std::string name;
	std::string flavor;
	// the picture for windows, among the textures
	std::string icon;
	std::vector<Level> levels;
	// none if players can't learn it
	std::optional<Place> place;
	// that a hero has at the beginning
	int first_level = 0;
};

struct SkillData
{
	// by the name in lower case
	std::unordered_map<std::string, Skill> skills;

	// ignores the case; null if there is none
	const Skill* find(std::string_view name) const;
};

SkillData load_skill_data(const formats::GameFiles& files, Episode episode);
} // namespace world
