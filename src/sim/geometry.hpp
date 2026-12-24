#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <glm/glm.hpp>

#include "world/level.hpp"

namespace sim
{
// what something solid looks like
struct SolidMesh
{
	std::vector<glm::vec3> vertices;
	// three for each triangle
	std::vector<uint32_t> indices;
	// for each triangle what it looks like, among the textures of the geometry; may be empty
	std::vector<uint32_t> textures;
};

struct SolidPlacement
{
	// among the meshes
	std::size_t mesh = 0;
	// only moves, turns and scales evenly
	glm::mat4 transform{1.0f};
	// doors aren't in the way of characters, who know how to open them
	bool is_door = false;
	// Only characters collide with it: one can look and shoot through it.
	bool is_barrier = false;
	// nothing collides with it, but players swim in it
	bool is_water = false;
	// only dragons collide with it
	bool is_dragon_wall = false;
	// "scenery/<name>" or "item/<id>" in lower case, for what can be taken away; empty for everything else
	std::string name;
};

// everything that one can't walk through
struct Geometry
{
	std::vector<SolidMesh> meshes;
	std::vector<SolidPlacement> placements;
	// Their names in lower case, without the end of the file's name. The first one is empty.
	std::vector<std::string> textures{std::string()};
	// Where something is that matters. Ways are only prepared around these places, as levels have kilometers of mountains around them; everywhere if there are none.
	std::vector<glm::vec3> places;
};

// of a level as it is at the beginning
Geometry build_geometry(const world::Level& level);
} // namespace sim
