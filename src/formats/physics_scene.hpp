#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace formats
{
// What the original's physics of a level know as solid (Physics.nxb), see docs/formats/physics.md.
struct PhysicsScene
{
	struct Mesh
	{
		std::string name;
		std::vector<std::array<float, 3>> vertices;
		// valid indices of vertices, three for each triangle
		std::vector<uint32_t> indices;
	};
	struct Body
	{
		// of what the artists made it from
		std::string name;
		// three rows of a matrix: turned, then moved by the last column
		std::array<float, 12> transform{};
		// among the meshes; those of other kinds aren't listed
		std::vector<std::size_t> meshes;
	};

	std::vector<Mesh> meshes;
	std::vector<Body> bodies;
};

// Throws a FormatError if the data isn't valid.
PhysicsScene read_physics_scene(std::span<const std::byte> data);
} // namespace formats
