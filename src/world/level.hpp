#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <glm/glm.hpp>

#include "formats/character_catalog.hpp"
#include "formats/game_files.hpp"
#include "model/animation.hpp"
#include "model/model.hpp"
#include "model/texture_cache.hpp"
#include "world/characters.hpp"
#include "world/episode.hpp"
#include "world/items.hpp"

// The places of the game, see docs/formats/world.md. Lengths are in meters, the third axis points up.
namespace world
{
// a model somewhere in a level
struct Placement
{
	// only for scenery, which the story can take away
	std::string name;
	// among those of the level
	std::size_t model = 0;
	glm::mat4 transform{1.0f};
	// it can't be seen from further away
	float max_distance = std::numeric_limits<float>::max();
	// whether one can't walk through it
	bool is_solid = true;
	// some only keep others from going there
	bool is_visible = true;
	// not even a dragon gets through, though others may
	bool stops_dragons = false;
};

// Something that nobody can see, but that keeps characters from going there.
struct Barrier
{
	std::string name;
	std::vector<glm::vec3> vertices;
	// three for each triangle
	std::vector<uint32_t> indices;
};

// Small plants on a square of the ground. There are so many that they are only worth drawing close to the camera.
struct GrassCell
{
	glm::vec3 center{0.0f};
	std::vector<Placement> placements;
};
// from its center to a side
constexpr float grass_cell_radius = 16.0f;

// one of the game's regions, or a part of it such as a cellar
struct Level
{
	std::string name;
	std::vector<model::Model> models;
	std::vector<Placement> placements;
	std::vector<Barrier> barriers;
	// the shapes of rivers and the like; their upper side is the surface
	std::vector<Barrier> waters;
	std::vector<GrassCell> grass;
	std::vector<Character> characters;
	std::vector<Item> items;
	// the model of each item, if it has one
	std::vector<std::optional<std::size_t>> item_models;
	// by model, for those that can move, such as doors and levers
	std::unordered_map<std::size_t, std::vector<model::Animation>> model_animations;

	// by model, for those that move all the time, such as fish and mills
	std::unordered_map<std::size_t, std::vector<model::Animation>> movements;

	// ignores the case; null if the item can't do it
	const model::Animation* find_animation(std::size_t item, std::string_view animation_name) const;
	// what couldn't be loaded and is left out, for the log
	std::vector<std::string> problems;
};

// the directories of all levels, such as "World/BrokenValley_2/Main"
std::vector<std::string> find_levels(const formats::GameFiles& files);

// Loads a level as it is at the beginning of an episode. Throws a std::runtime_error if there is no such level, a FormatError if its main files aren't valid.
Level load_level(const formats::GameFiles& files, const formats::CharacterCatalog& catalog, Episode episode, std::string_view directory, model::TextureCache& textures);
} // namespace world
