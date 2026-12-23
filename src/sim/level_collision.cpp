#include "sim/level_collision.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

#include <glm/glm.hpp>

namespace sim
{
std::unique_ptr<Collision> build_collision(const world::Level& level)
{
	std::vector<SolidMesh> meshes(level.models.size());
	for (std::size_t i = 0; i < meshes.size(); i++)
	{
		const std::vector<glm::mat4> node_places = level.models[i].place_nodes(level.models[i].get_poses());
		for (const model::Mesh& mesh : level.models[i].meshes)
		{
			const model::Material& material = mesh.material;
			// one can go through leaves, cobwebs and water
			if (material.is_water || material.has_soft_normals || material.blend != model::Material::Blend::None || !mesh.skinning.empty()) continue;
			const uint32_t first = uint32_t(meshes[i].vertices.size());
			const glm::mat4& place = node_places[mesh.node];
			for (const model::Vertex& vertex : mesh.vertices) meshes[i].vertices.push_back(glm::vec3(place * glm::vec4(vertex.position, 1.0f)));
			for (const uint32_t index : mesh.indices) meshes[i].indices.push_back(first + index);
		}
	}
	std::vector<SolidPlacement> placements;
	const auto add_placement = [&](std::size_t model, const glm::mat4& transform)
	{
		if (!meshes[model].indices.empty()) placements.push_back({.mesh = model, .transform = transform});
	};
	for (const world::Placement& placement : level.placements)
	{
		if (placement.is_solid) add_placement(placement.model, placement.transform);
	}
	for (std::size_t i = 0; i < level.items.size(); i++)
	{
		// the small ones lie around, and nobody should stumble over them
		if (level.item_models[i] && (level.items[i].type == "Door" || level.items[i].type == "Container")) add_placement(*level.item_models[i], level.items[i].transform);
	}
	return std::make_unique<Collision>(meshes, placements);
}
} // namespace sim
