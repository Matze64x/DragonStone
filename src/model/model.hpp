#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "formats/nif.hpp"

// What the game's models are for the engine, whatever files they come from. The third axis points up. Characters are in centimeters,
// everything else is in meters.
namespace model
{
// where something is, relative to its parent
struct Pose
{
	glm::vec3 translation{0.0f};
	glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
	float scale = 1.0f;
};

glm::mat4 to_matrix(const Pose& pose);

struct Node
{
	std::string name;
	// comes before this one; none for a root
	std::optional<uint32_t> parent;
	Pose pose;
};

struct Texture
{
	// the same for all uses of the texture
	std::string name;
	std::shared_ptr<const formats::NifPixels> pixels;
	bool repeats_u = true;
	bool repeats_v = true;
};

struct Material
{
	enum class Blend : uint8_t
	{
		None,
		Alpha,
		Additive
	};

	std::optional<Texture> color;
	// its first two numbers are in alpha and green
	std::optional<Texture> normal;
	std::optional<Texture> specular;
	std::optional<Texture> glow;
	Blend blend = Blend::None;
	// what is less opaque isn't drawn; 0 draws everything
	float alpha_threshold = 0.0f;
	bool is_two_sided = false;
	bool writes_depth = true;
	glm::vec3 specular_color{0.0f};
	glm::vec3 emission{0.0f};
	float glossiness = 0.0f;
	float opacity = 1.0f;
};

struct Vertex
{
	glm::vec3 position;
	glm::vec3 normal;
	// the fourth number is -1 if the bitangent points the other way, or 0 if there is no tangent
	glm::vec4 tangent;
	glm::vec2 uv;
	glm::vec4 color;
};

constexpr std::size_t weights_per_vertex = 4;

struct Skinning
{
	// among the bones of the mesh
	std::array<uint16_t, weights_per_vertex> bones{};
	// their sum is 1
	std::array<float, weights_per_vertex> weights{};
};

struct Bone
{
	uint32_t node = 0;
	// from the mesh to the node, as they were when they were connected
	glm::mat4 from_mesh{1.0f};
};

struct Mesh
{
	std::string name;
	// that it moves with, unless it has bones
	uint32_t node = 0;
	std::vector<Vertex> vertices;
	// as many as vertices, or none if the mesh is rigid
	std::vector<Skinning> skinning;
	std::vector<Bone> bones;
	std::vector<uint32_t> indices;
	Material material;
};

struct Model
{
	std::vector<Node> nodes;
	std::vector<Mesh> meshes;

	std::optional<uint32_t> find_node(std::string_view name) const;
	std::vector<Pose> get_poses() const;
	// where the nodes are in the model if they have these poses
	std::vector<glm::mat4> place_nodes(std::span<const Pose> poses) const;
};

struct Bounds
{
	glm::vec3 min{std::numeric_limits<float>::max()};
	glm::vec3 max{std::numeric_limits<float>::lowest()};

	bool is_empty() const { return min.x > max.x; }
	void add(glm::vec3 point);
};

// of all vertices with the nodes at these places
Bounds find_bounds(const Model& model, std::span<const glm::mat4> node_places);
} // namespace model
