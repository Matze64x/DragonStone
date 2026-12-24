#pragma once

#include <string>
#include <utility>
#include <vector>

#include "formats/game_files.hpp"

namespace world
{
// What a hero of Flames of Vengeance begins with, as that story goes on after the first one.
struct HeroPreset
{
	// such as "warrior"
	std::string name;
	int vitality = 1;
	int strength = 1;
	int dexterity = 1;
	int intelligence = 1;
	int spirit = 1;
	// with their levels
	std::vector<std::pair<std::string, int>> skills;
};

std::vector<HeroPreset> load_hero_presets(const formats::GameFiles& files);
} // namespace world
