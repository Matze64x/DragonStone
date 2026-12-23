#include "world/tree_builder.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include <glm/gtc/quaternion.hpp>

namespace world
{
namespace
{
constexpr glm::vec3 up(0.0f, 0.0f, 1.0f);
// SpeedTree's own numbers of branches and leaves are for trees that are only seen from close by
constexpr std::size_t max_branches = 90;
constexpr std::size_t max_leaves = 260;
// what is thinner than that, relative to the size, isn't drawn
constexpr float min_radius = 0.0012f;
constexpr float leaf_alpha_threshold = 0.4f;

class TreeBuilder
{
public:
	TreeBuilder(const formats::SptTree& tree, float size, uint32_t seed) : tree(tree), size(size), random(seed) {}

	void grow()
	{
		// Some files begin with other levels, which belong to parts that aren't used. The trunk is the last one that grows from the ground.
		constexpr float ground_angle = -45.0f;
		std::size_t trunk = 0;
		for (std::size_t i = 0; i + 1 < tree.levels.size(); i++)
		{
			if (tree.levels[i].start_angle.get(0.0f) < ground_angle) trunk = i;
		}
		grow_branch(trunk, glm::vec3(0.0f), up, 0.0f);
	}

	model::Mesh bark;
	struct LeafPlace
	{
		glm::vec3 position;
		glm::vec3 direction;
	};
	std::vector<LeafPlace> leaf_places;

	float get_random(float min, float max) { return min + (max - min) * float(random() & 0xffffff) / float(0xffffff); }

private:
	const formats::SptTree& tree;
	float size;
	// its numbers are the same everywhere, unlike those of the distributions
	std::mt19937 random;
	std::size_t branch_count = 0;

	float get(const formats::SptTree::Curve& curve, float x) { return curve.get(x) + get_random(-curve.variance, curve.variance); }

	static glm::vec3 find_side(glm::vec3 direction)
	{
		return glm::normalize(glm::cross(direction, std::abs(direction.z) < 0.9f ? up : glm::vec3(1.0f, 0.0f, 0.0f)));
	}

	void grow_branch(std::size_t level_index, glm::vec3 position, glm::vec3 direction, float place_on_parent)
	{
		const formats::SptTree::Level& level = tree.levels[level_index];
		// the last one only stands for the leaves
		if (level_index + 1 >= tree.levels.size())
		{
			leaf_places.push_back({position, direction});
			return;
		}
		if (++branch_count > max_branches) return;
		const float length = std::max(get(level.length, place_on_parent), 0.0f) * size;
		const float radius = std::max(get(level.radius, place_on_parent), 0.0f) * size;
		const std::size_t segment_count = std::max<std::size_t>(level.segment_count, level_index == 0 ? 6 : 3);
		std::vector<glm::vec3> points{position};
		std::vector<glm::vec3> directions{direction};
		for (std::size_t i = 1; i <= segment_count; i++)
		{
			constexpr float gravity_strength = 0.35f;
			constexpr float disturbance_strength = 0.06f;
			const float part = float(i) / float(segment_count);
			const float disturbance = std::clamp(std::abs(level.disturbance.get(part)) + level.disturbance.variance, 0.0f, 3.0f) * disturbance_strength;
			const glm::vec3 shift(get_random(-1.0f, 1.0f), get_random(-1.0f, 1.0f), get_random(-1.0f, 1.0f));
			direction = glm::normalize(direction + up * level.gravity.get(part) * gravity_strength / float(segment_count) + shift * disturbance);
			position += direction * length / float(segment_count);
			points.push_back(position);
			directions.push_back(direction);
		}
		if (radius > min_radius * size) add_tube(points, directions, radius, level);

		const std::size_t child_count = std::size_t(std::lround(std::max(level.child_count, 0.0f)));
		const bool has_leaves = level_index + 2 >= tree.levels.size();
		// as many as there is room for, evenly along the branch
		const std::size_t shown_count = std::min(child_count, has_leaves ? max_leaves : max_branches / 2);
		constexpr float golden_angle = 2.399963f;
		const float first_turn = get_random(0.0f, 2.0f * std::numbers::pi_v<float>);
		for (std::size_t i = 0; i < shown_count; i++)
		{
			const float place = std::clamp(glm::mix(level.first_child, level.last_child, (float(i) + get_random(0.0f, 1.0f)) / float(shown_count)), 0.0f, 1.0f);
			const float segment = place * float(segment_count);
			const std::size_t index = std::min(std::size_t(segment), segment_count - 1);
			const glm::vec3 start = glm::mix(points[index], points[index + 1], segment - float(index));
			const glm::vec3 axis = directions[index + 1];
			const formats::SptTree::Level& child = tree.levels[level_index + 1];
			const float angle = glm::radians(get(child.start_angle, place));
			const glm::vec3 side = glm::angleAxis(first_turn + float(i) * golden_angle, axis) * find_side(axis);
			grow_branch(level_index + 1, start, glm::normalize(axis * std::cos(angle) + side * std::abs(std::sin(angle))), place);
		}
	}

	void add_tube(const std::vector<glm::vec3>& points, const std::vector<glm::vec3>& directions, float radius, const formats::SptTree::Level& level)
	{
		const uint32_t side_count = std::max(level.side_count, 5u);
		const uint32_t first = uint32_t(bark.vertices.size());
		float length = 0.0f;
		// keeps its direction from one ring to the next, or the tube would be twisted
		glm::vec3 side = find_side(directions[0]);
		for (std::size_t i = 0; i < points.size(); i++)
		{
			const float part = float(i) / float(points.size() - 1);
			if (i > 0) length += glm::distance(points[i], points[i - 1]);
			side = glm::normalize(side - directions[i] * glm::dot(side, directions[i]));
			const glm::vec3 other = glm::cross(directions[i], side);
			// some curves for the radius end before the branch does
			const float ring_radius = radius * std::max(level.radius_scale.get(part), i + 1 < points.size() ? 0.1f : 0.02f);
			for (uint32_t j = 0; j <= side_count; j++)
			{
				const float angle = 2.0f * std::numbers::pi_v<float> * float(j) / float(side_count);
				const glm::vec3 normal = side * std::cos(angle) + other * std::sin(angle);
				const glm::vec2 uv(float(j) / float(side_count), -length / std::max(radius * 6.0f, 0.1f));
				bark.vertices.push_back({.position = points[i] + normal * ring_radius, .normal = normal, .tangent = glm::vec4(-side * std::sin(angle) + other * std::cos(angle), 1.0f), .uv = uv, .second_uv = uv, .color = glm::vec4(1.0f)});
			}
		}
		for (uint32_t i = 0; i + 1 < points.size(); i++)
		{
			for (uint32_t j = 0; j < side_count; j++)
			{
				const uint32_t a = first + i * (side_count + 1) + j;
				const uint32_t b = a + side_count + 1;
				bark.indices.insert(bark.indices.end(), {a, a + 1, b + 1, a, b + 1, b});
			}
		}
	}
};

std::optional<model::Texture> load_texture(std::string_view name, model::TextureCache& textures)
{
	if (name.empty()) return std::nullopt;
	model::Texture texture{.name = model::TextureCache::to_file_name(name), .pixels = nullptr};
	texture.pixels = textures.load(texture.name);
	return texture.pixels ? std::optional(std::move(texture)) : std::nullopt;
}

// Each leaf is a picture with a whole twig. They are lit as if they were a part of a round treetop, which looks softer than single squares.
model::Mesh build_leaves(const formats::SptTree& tree, float size, TreeBuilder& builder, model::TextureCache& textures)
{
	model::Mesh mesh;
	mesh.name = "Leaves";
	mesh.material.is_two_sided = true;
	mesh.material.has_soft_normals = true;
	mesh.material.alpha_threshold = leaf_alpha_threshold;
	const bool has_atlas = tree.atlas_leaves.size() >= tree.leaves.size();
	mesh.material.color = load_texture(has_atlas ? tree.atlas + ".dds" : tree.leaves[0].texture, textures);
	if (!mesh.material.color) mesh.material.color = load_texture(tree.leaves[0].texture, textures);
	if (!mesh.material.color) return mesh;
	std::vector<TreeBuilder::LeafPlace>& places = builder.leaf_places;
	const std::size_t step = std::max<std::size_t>((places.size() + max_leaves - 1) / max_leaves, 1);
	glm::vec3 center(0.0f);
	for (const TreeBuilder::LeafPlace& place : places) center += place.position / float(places.size());
	for (std::size_t i = 0; i < places.size(); i += step)
	{
		const std::size_t kind = (i / step) % tree.leaves.size();
		const formats::SptTree::Leaf& leaf = tree.leaves[kind];
		const formats::SptTree::Rectangle part = has_atlas ? tree.atlas_leaves[kind] : formats::SptTree::Rectangle();
		glm::vec3 outwards = places[i].position - center;
		outwards = glm::length(outwards) > 0.01f ? glm::normalize(outwards + up * 0.3f) : up;
		// faces outwards, more or less
		const glm::vec3 facing = glm::normalize(outwards + glm::vec3(builder.get_random(-0.8f, 0.8f), builder.get_random(-0.8f, 0.8f), builder.get_random(-0.5f, 0.5f)));
		const glm::vec3 right = glm::normalize(glm::cross(std::abs(facing.z) < 0.95f ? up : glm::vec3(0.0f, 1.0f, 0.0f), facing));
		const glm::vec3 top = glm::cross(facing, right);
		const glm::vec2 extent = glm::vec2(leaf.size[0], leaf.size[1]) * size * builder.get_random(0.85f, 1.2f);
		const uint32_t first = uint32_t(mesh.vertices.size());
		// deeper within the treetop, less light gets through
		const float shade = glm::mix(0.55f, 1.0f, glm::clamp(glm::length(places[i].position - center) / (size * 0.25f), 0.0f, 1.0f));
		for (const glm::vec2 corner : {glm::vec2(0.0f, 0.0f), glm::vec2(1.0f, 0.0f), glm::vec2(1.0f, 1.0f), glm::vec2(0.0f, 1.0f)})
		{
			const glm::vec3 position = places[i].position + right * (corner.x - leaf.origin[0]) * extent.x + top * (corner.y - leaf.origin[1]) * extent.y;
			const glm::vec2 uv(glm::mix(part.left, part.right, corner.x), glm::mix(part.bottom, part.top, corner.y));
			mesh.vertices.push_back({.position = position, .normal = outwards, .tangent = glm::vec4(0.0f), .uv = uv, .second_uv = uv, .color = glm::vec4(glm::vec3(shade), 1.0f)});
		}
		mesh.indices.insert(mesh.indices.end(), {first, first + 1, first + 2, first, first + 2, first + 3});
	}
	return mesh;
}
} // namespace

model::Model build_tree(const formats::SptTree& tree, float size, uint32_t seed, model::TextureCache& textures)
{
	TreeBuilder builder(tree, size, seed);
	builder.grow();
	model::Model model;
	model.nodes.push_back({.name = "Tree", .parent = std::nullopt, .pose = {}});
	builder.bark.name = "Bark";
	builder.bark.material.color = load_texture(tree.bark_texture, textures);
	// without one, it isn't meant to be seen
	if (!builder.bark.indices.empty() && builder.bark.material.color) model.meshes.push_back(std::move(builder.bark));
	if (!builder.leaf_places.empty() && !tree.leaves.empty())
	{
		model::Mesh leaves = build_leaves(tree, size, builder, textures);
		if (!leaves.indices.empty()) model.meshes.push_back(std::move(leaves));
	}
	return model;
}
} // namespace world
