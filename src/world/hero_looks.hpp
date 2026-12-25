#pragma once

#include <array>
#include <string>
#include <vector>

#include "formats/game_files.hpp"

namespace world
{
// what players can choose for a hero of one gender
struct HeroLooks
{
	struct Choice
	{
		// of the mesh or the bank with sounds
		std::string name;
		std::string title;
	};
	struct Hair
	{
		std::string title;
		// the title is that of the color
		std::vector<Choice> colors;
	};

	std::vector<Choice> faces;
	std::vector<Hair> hairs;
	std::vector<Choice> voices;
};

// First those of men, then those of women. Empty if the game doesn't have the file.
std::array<HeroLooks, 2> load_hero_looks(const formats::GameFiles& files);
} // namespace world
