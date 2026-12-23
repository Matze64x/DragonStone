#pragma once

#include <cstddef>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include <glm/glm.hpp>

#include "formats/character_catalog.hpp"
#include "formats/game_files.hpp"
#include "formats/xml_document.hpp"
#include "model/model.hpp"
#include "model/texture_cache.hpp"

// The places of the game, see docs/formats/world.md. Lengths are in meters, the third axis points up.
namespace world
{
// a model somewhere in a level
struct Placement
{
	// among those of the level
	std::size_t model = 0;
	glm::mat4 transform{1.0f};
	// it can't be seen from further away
	float max_distance = std::numeric_limits<float>::max();
};

// one of the game's regions, or a part of it such as a cellar
struct Level
{
	std::string name;
	std::vector<model::Model> models;
	std::vector<Placement> placements;
	// what couldn't be loaded and is left out, for the log
	std::vector<std::string> problems;
};

// the directories of all levels, such as "World/BrokenValley_2/Main"
std::vector<std::string> find_levels(const formats::GameFiles& files);

// Loads what doesn't move: the ground, buildings and scenery. Throws a std::runtime_error if there is no such level, a FormatError if its main
// files aren't valid.
Level load_level(const formats::GameFiles& files, const formats::CharacterCatalog& catalog, std::string_view directory, model::TextureCache& textures);

// the three rows are stored from the last to the first one
glm::mat3 read_rotation(const formats::XmlElement& element);
glm::vec3 read_vector(const formats::XmlElement& element);
} // namespace world
