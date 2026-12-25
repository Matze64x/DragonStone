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
#include "model/particles.hpp"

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
	// Its third axis always points towards the camera, whatever the pose is, and the second one up.
	bool is_billboard = false;
};

struct Texture
{
	// the same for all uses of the texture
	std::string name;
	std::shared_ptr<const formats::NifPixels> pixels;
	bool repeats_u = true;
	bool repeats_v = true;
};

// The ground, painted with several layers one over the other.
struct Ground
{
	struct Layer
	{
		Texture color;
		std::optional<Texture> normal;
		// how often it is repeated within the second texture coordinates
		float tiling = 1.0f;
		// that tells where it is: one of the four channels of both masks one after the other; none for the lowest layer, which is everywhere
		std::optional<uint32_t> mask_channel;
	};

	// from the lowest to the highest one
	std::vector<Layer> layers;
	// these use the first texture coordinates
	std::array<std::optional<Texture>, 2> masks;
	std::optional<Texture> normal;
};
// more than two masks can tell
constexpr std::size_t max_ground_layers = 9;

// how a picture lies on a mesh: moved, then turned and scaled around the center
struct PicturePlace
{
	glm::vec2 offset{0.0f};
	glm::vec2 scale{1.0f};
	float angle = 0.0f;
	glm::vec2 center{0.5f};
};

// What changes about a material over time, such as flowing water. What isn't there stays as it is.
struct MaterialChanges
{
	struct Picture
	{
		std::optional<Curve> offset_u;
		std::optional<Curve> offset_v;
		std::optional<Curve> angle;
		std::optional<Curve> scale_u;
		std::optional<Curve> scale_v;
	};

	std::optional<Curve> opacity;
	// red, green and blue
	std::optional<std::array<Curve, 3>> emission;
	// of color, shade and detail
	std::array<Picture, 3> pictures;
};

struct Material
{
	enum class Blend : uint8_t
	{
		None,
		Alpha,
		Additive,
		// takes its color away from what is behind, such as blood, whose pictures are cyan
		Filter
	};

	// if there is one, it replaces the textures
	std::shared_ptr<const Ground> ground;
	bool is_water = false;
	// Of a river or a waterfall, whose pictures show the foam: how much of it there is. Nothing for everything else.
	std::optional<float> foam;
	// what flowing water gives to what is in it
	glm::vec3 water_color{0.5f};
	// a glow in the air instead of the textures, whose color is the emission
	bool is_force_field = false;
	std::optional<Texture> color;
	// its first two numbers are in alpha and green
	std::optional<Texture> normal;
	std::optional<Texture> specular;
	std::optional<Texture> glow;
	// Both are multiplied with the color: the first one makes it darker, the second one also brighter.
	std::optional<Texture> shade;
	std::optional<Texture> detail;
	// they use the second set of coordinates
	bool has_second_shade = false;
	bool has_second_detail = false;
	// of color, shade and detail
	std::array<PicturePlace, 3> places;
	MaterialChanges changes;
	Blend blend = Blend::None;
	// of Additive: its alpha doesn't matter
	bool ignores_alpha = false;
	// what is less opaque isn't drawn; 0 draws everything
	float alpha_threshold = 0.0f;
	bool is_two_sided = false;
	// The normals are the same for both sides, as they aren't those of the triangles: leaves and grass.
	bool has_soft_normals = false;
	bool writes_depth = true;
	glm::vec3 specular_color{0.0f};
	glm::vec3 emission{0.0f};
	float glossiness = 0.0f;
	float opacity = 1.0f;

	// otherwise, a mesh needs a MaterialState
	bool is_constant() const;
};

// a material at some time
struct MaterialState
{
	// A place on the picture is the product of each row with the coordinates and 1.
	struct Picture
	{
		glm::vec3 u{1.0f, 0.0f, 0.0f};
		glm::vec3 v{0.0f, 1.0f, 0.0f};
	};

	glm::vec3 emission{0.0f};
	float opacity = 1.0f;
	std::array<Picture, 3> pictures;
};

MaterialState get_state(const Material& material, float seconds);

struct Vertex
{
	glm::vec3 position;
	glm::vec3 normal;
	// the fourth number is -1 if the bitangent points the other way, or 0 if there is no tangent
	glm::vec4 tangent;
	glm::vec2 uv;
	// the same as the first ones if there is only one set
	glm::vec2 second_uv;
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
	// of the original's shaders
	std::string material_name;
	// that it moves with, unless it has bones
	uint32_t node = 0;
	std::vector<Vertex> vertices;
	// as many as vertices, or none if the mesh is rigid
	std::vector<Skinning> skinning;
	std::vector<Bone> bones;
	std::vector<uint32_t> indices;
	Material material;
};

struct ParticleSystem
{
	ParticleSource source;
	Material material;
};

struct Model
{
	std::vector<Node> nodes;
	std::vector<Mesh> meshes;
	std::vector<ParticleSystem> particles;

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
