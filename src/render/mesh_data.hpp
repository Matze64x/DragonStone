#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include <glm/glm.hpp>

#include "model/model.hpp"

namespace render
{
// laid out like in model_common.slang
struct GpuVertex
{
	glm::vec3 position;
	glm::vec3 normal;
	glm::vec4 tangent;
	glm::vec2 uv;
	glm::vec2 second_uv;
	uint32_t color;
};
static_assert(sizeof(GpuVertex) == 60);

// A mesh as the GPU gets it, with coarser versions for when it is far away.
struct MeshData
{
	struct Level
	{
		// among the indices
		uint32_t first_index = 0;
		uint32_t index_count = 0;
		// how far it is from the original at most, in units of the mesh
		float error = 0.0f;
	};

	std::vector<GpuVertex> vertices;
	// of all levels; all of them use the same vertices
	std::vector<uint32_t> indices;
	// from the finest one, which is the original, to the coarsest one
	std::vector<Level> levels;
	glm::vec3 center{0.0f};
	float radius = 0.0f;
};

// one for each mesh of the model; threads can do that at once
std::vector<MeshData> prepare_meshes(const model::Model& model);
} // namespace render
