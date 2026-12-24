#pragma once

#include <string>
#include <string_view>
#include <unordered_map>

#include "formats/game_files.hpp"

namespace world
{
// What short things such as explosions and blood look like, and longer ones such as magic lights: their animated models, by their names in lower case.
struct EffectData
{
	struct Kind
	{
		std::string model_file;
		// until something ends it
		bool is_lasting = false;
	};
	std::unordered_map<std::string, Kind> kinds;

	// ignores the case; null if there is none
	const Kind* find(std::string_view name) const;
};

EffectData load_effect_data(const formats::GameFiles& files);
} // namespace world
