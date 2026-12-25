#include "render/mesh_data.hpp"

#include <algorithm>

#include <meshoptimizer.h>

namespace render
{
namespace
{
uint32_t pack_color(glm::vec4 color)
{
	const glm::uvec4 bytes(glm::round(glm::clamp(color, 0.0f, 1.0f) * 255.0f));
	return bytes.r | bytes.g << 8 | bytes.b << 16 | bytes.a << 24;
}

void add_levels(MeshData& data, const model::Mesh& mesh)
{
	constexpr std::size_t max_levels = 5;
	constexpr std::size_t min_index_count = 3 * 64;
	constexpr float reduction = 0.5f;
	// less than that isn't worth another level
	constexpr float min_reduction = 0.8f;
	// relative to the size of the mesh
	constexpr float max_error = 0.1f;
	// how much a wrong normal or place in the texture counts
	constexpr float weights[]{0.5f, 0.5f, 0.5f, 0.2f, 0.2f};
	const model::Material& material = mesh.material;
	// Leaves and the like would lose whole pieces, and water and what is transparent is simple anyway.
	if (material.alpha_threshold > 0.0f || material.is_water || material.has_soft_normals || material.blend != model::Material::Blend::None) return;
	static_assert(offsetof(GpuVertex, position) == 0);
	static_assert(offsetof(GpuVertex, uv) == offsetof(GpuVertex, normal) + sizeof(glm::vec3) + sizeof(glm::vec4));
	// normal and texture coordinates next to each other
	struct Attributes
	{
		glm::vec3 normal;
		glm::vec2 uv;
	};
	std::vector<Attributes> attributes;
	attributes.reserve(data.vertices.size());
	for (const GpuVertex& vertex : data.vertices) attributes.push_back({.normal = vertex.normal, .uv = vertex.uv});
	const float scale = meshopt_simplifyScale(&data.vertices[0].position.x, data.vertices.size(), sizeof(GpuVertex));
	// the parts of the ground have to fit together
	const unsigned int options = material.ground ? unsigned(meshopt_SimplifyLockBorder) : 0u;
	std::vector<uint32_t> last(data.indices);
	while (data.levels.size() < max_levels && last.size() > min_index_count)
	{
		const std::size_t target = std::size_t(float(last.size() / 3) * reduction) * 3;
		std::vector<uint32_t> next(last.size());
		float error = 0.0f;
		next.resize(meshopt_simplifyWithAttributes(next.data(), last.data(), last.size(), &data.vertices[0].position.x, data.vertices.size(), sizeof(GpuVertex), &attributes[0].normal.x, sizeof(Attributes), weights, std::size(weights), nullptr, target, max_error, options, &error));
		if (next.empty() || float(next.size()) > float(last.size()) * min_reduction) return;
		meshopt_optimizeVertexCache(next.data(), next.data(), next.size(), data.vertices.size());
		// the errors of all steps add up
		data.levels.push_back({.first_index = uint32_t(data.indices.size()), .index_count = uint32_t(next.size()), .error = data.levels.back().error + error * scale});
		data.indices.insert(data.indices.end(), next.begin(), next.end());
		last = std::move(next);
	}
}
} // namespace

std::vector<MeshData> prepare_meshes(const model::Model& model)
{
	std::vector<MeshData> prepared;
	prepared.reserve(model.meshes.size());
	for (const model::Mesh& mesh : model.meshes)
	{
		MeshData& data = prepared.emplace_back();
		data.vertices.reserve(mesh.vertices.size());
		model::Bounds bounds;
		for (const model::Vertex& vertex : mesh.vertices)
		{
			data.vertices.push_back({.position = vertex.position, .normal = vertex.normal, .tangent = vertex.tangent, .uv = vertex.uv, .second_uv = vertex.second_uv, .color = pack_color(vertex.color)});
			bounds.add(vertex.position);
		}
		data.center = (bounds.min + bounds.max) / 2.0f;
		for (const model::Vertex& vertex : mesh.vertices) data.radius = std::max(data.radius, glm::distance(data.center, vertex.position));
		data.indices = mesh.indices;
		data.levels.push_back({.first_index = 0, .index_count = uint32_t(mesh.indices.size()), .error = 0.0f});
		if (!data.vertices.empty()) add_levels(data, mesh);
	}
	return prepared;
}
} // namespace render
