#include "sim/geometry.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <glm/glm.hpp>

#include "formats/text.hpp"
#include "world/buildings.hpp"

namespace sim
{
namespace
{
std::string find_texture(const model::Material& material)
{
	// of the painted ground, the layer that is everywhere
	const model::Texture* const texture = material.ground && !material.ground->layers.empty() ? &material.ground->layers.front().color : material.color ? &*material.color : nullptr;
	if (!texture) return {};
	std::string name = formats::to_lower(texture->name);
	name.erase(0, name.find_last_of("/\\") + 1);
	return name.substr(0, name.rfind('.'));
}

// large things that nobody can carry away
bool is_fixture(const world::Item& item, const model::Model& model)
{
	constexpr float min_width = 0.5f;
	constexpr float min_height = 0.4f;
	if (item.can_pick_up || item.can_walk_through || item.type == "Ladder") return false;
	// light and smoke
	if (std::ranges::any_of(model.meshes, [](const model::Mesh& mesh) { return mesh.material.blend != model::Material::Blend::None; })) return false;
	const model::Bounds bounds = model::find_bounds(model, model.place_nodes(model.get_poses()));
	const glm::vec3 size = bounds.max - bounds.min;
	return item.type == "PressurePlate" || (std::min(size.x, size.y) > min_width && size.z > min_height);
}
} // namespace

Geometry build_geometry(const world::Level& level)
{
	Geometry geometry;
	std::unordered_map<std::string, uint32_t> textures{{std::string(), 0}};
	std::vector<SolidMesh>& meshes = geometry.meshes;
	meshes.resize(level.models.size());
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
			const auto [texture, is_new] = textures.try_emplace(find_texture(material), uint32_t(geometry.textures.size()));
			if (is_new) geometry.textures.push_back(texture->first);
			meshes[i].textures.resize(meshes[i].indices.size() / 3, texture->second);
		}
	}
	const auto add_placement = [&](std::size_t model, const glm::mat4& transform, bool is_door, std::string name)
	{
		if (!meshes[model].indices.empty()) geometry.placements.push_back({.mesh = model, .transform = transform, .is_door = is_door, .name = std::move(name)});
	};
	for (const world::Placement& placement : level.placements)
	{
		if (!placement.is_solid && !placement.stops_dragons) continue;
		const std::size_t count = geometry.placements.size();
		add_placement(placement.model, placement.transform, false, placement.name.empty() ? std::string() : "scenery/" + formats::to_lower(placement.name));
		if (!placement.is_solid && geometry.placements.size() > count) geometry.placements.back().is_dragon_wall = true;
	}
	for (std::size_t i = 0; i < level.items.size(); i++)
	{
		// the small ones lie around, and nobody should stumble over them
		const world::Item& item = level.items[i];
		// ways don't lead over what may move away
		const bool can_move = item.type == "Door" || item.type == "Platform";
		if (level.item_models[i] && (can_move || item.type == "Container" || item.type == world::building_type || is_fixture(item, level.models[*level.item_models[i]]))) add_placement(*level.item_models[i], item.transform, can_move, "item/" + item.id);
	}
	const auto add_invisible = [&](const world::Barrier& barrier, bool is_water)
	{
		geometry.placements.push_back({.mesh = geometry.meshes.size(), .is_barrier = !is_water, .is_water = is_water, .name = {}});
		geometry.meshes.push_back({.vertices = barrier.vertices, .indices = barrier.indices, .textures = {}});
	};
	for (const world::Barrier& barrier : level.barriers) add_invisible(barrier, false);
	for (const world::Barrier& water : level.waters) add_invisible(water, true);
	for (const world::Character& character : level.characters) geometry.places.push_back(character.position);
	for (const world::Item& item : level.items) geometry.places.push_back(glm::vec3(item.transform[3]));
	return geometry;
}
} // namespace sim
