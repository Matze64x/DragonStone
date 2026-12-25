#include "sim/geometry.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <glm/glm.hpp>

#include "formats/texel.hpp"
#include "formats/text.hpp"
#include "world/buildings.hpp"

namespace sim
{
namespace
{
std::string get_short_name(const model::Texture& texture)
{
	std::string name = formats::to_lower(texture.name);
	name.erase(0, name.find_last_of("/\\") + 1);
	return name.substr(0, name.rfind('.'));
}

// The layer of a painted ground that one sees most of. It is drawn from the highest one down, like in ground.frag.slang.
std::size_t find_top_layer(const model::Ground& ground, glm::vec2 uv)
{
	std::array<std::array<float, 4>, 2> strengths{};
	for (std::size_t i = 0; i < strengths.size(); i++)
	{
		if (ground.masks[i] && ground.masks[i]->pixels) strengths[i] = formats::read_texel(*ground.masks[i]->pixels, uv.x, uv.y);
	}
	std::size_t best = 0;
	float best_strength = 0.0f;
	float rest = 1.0f;
	for (std::size_t i = ground.layers.size(); i-- > 0;)
	{
		const std::optional<uint32_t> channel = ground.layers[i].mask_channel;
		const float strength = channel ? strengths.at(*channel / 4)[*channel % 4] * rest : rest;
		if (strength > best_strength)
		{
			best = i;
			best_strength = strength;
		}
		rest -= strength;
	}
	return best;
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
			const auto get_number = [&](const model::Texture& texture)
			{
				const auto [entry, is_new] = textures.try_emplace(get_short_name(texture), uint32_t(geometry.textures.size()));
				if (is_new) geometry.textures.push_back(entry->first);
				return entry->second;
			};
			std::vector<uint32_t>& mesh_textures = meshes[i].textures;
			if (!material.ground || material.ground->layers.empty())
			{
				mesh_textures.resize(meshes[i].indices.size() / 3, material.color ? get_number(*material.color) : 0);
				continue;
			}
			std::vector<uint32_t> layers;
			for (const model::Ground::Layer& layer : material.ground->layers) layers.push_back(get_number(layer.color));
			for (std::size_t j = 0; j + 2 < mesh.indices.size(); j += 3)
			{
				const glm::vec2 middle = (mesh.vertices[mesh.indices[j]].uv + mesh.vertices[mesh.indices[j + 1]].uv + mesh.vertices[mesh.indices[j + 2]].uv) / 3.0f;
				mesh_textures.push_back(layers[find_top_layer(*material.ground, middle)]);
			}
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
