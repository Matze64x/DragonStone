#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <variant>
#include <vector>

// What the engine uses of the block types in Gamebryo files, see docs/formats/nif.md. The third coordinate points up.
namespace formats
{
using Float2 = std::array<float, 2>;
using Float3 = std::array<float, 3>;
using Float4 = std::array<float, 4>;

// the index of another block, or this
constexpr uint32_t no_block = 0xffffffff;

struct NifTransform
{
	Float3 translation{};
	// row by row, for multiplying a column with it
	std::array<float, 9> rotation{1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f};
	float scale = 1.0f;
};

// what most blocks start with
struct NifObject
{
	std::string name;
	std::vector<uint32_t> extra_data;
	uint32_t controller = no_block;
};

// something that is at a place relative to its parent
struct NifPlaced : NifObject
{
	uint16_t flags = 0;
	NifTransform transform;
	std::vector<uint32_t> properties;

	bool is_hidden() const { return flags & 1; }
};

struct NifNode : NifPlaced
{
	enum class Kind
	{
		Plain,
		// turns towards the camera
		Billboard,
		// only one of the children is shown, depending on the distance
		Lod
	};

	Kind kind = Kind::Plain;
	// may contain no_block
	std::vector<uint32_t> children;
	// of Lod: a NifLodRanges
	uint32_t lod_ranges = no_block;
};

struct NifLodRanges
{
	struct Range
	{
		float near_distance = 0.0f;
		float far_distance = 0.0f;
	};

	Float3 center{};
	// one per child of the node
	std::vector<Range> ranges;
};

struct NifMesh : NifPlaced
{
	// a NifMeshData
	uint32_t data = no_block;
	// a NifSkin
	uint32_t skin = no_block;
	// of the original's shaders
	std::string material_name;
};

struct NifMeshData
{
	std::vector<Float3> positions;
	// as many as positions, or none
	std::vector<Float3> normals;
	std::vector<Float3> tangents;
	std::vector<Float3> bitangents;
	std::vector<Float4> colors;
	std::vector<std::vector<Float2>> uv_sets;
	// valid indices of vertices
	std::vector<std::array<uint16_t, 3>> triangles;
	Float3 center{};
	float radius = 0.0f;
};

struct NifSkin
{
	// a NifSkinData
	uint32_t data = no_block;
	// the bones are below it
	uint32_t root = no_block;
	std::vector<uint32_t> bones;
};

struct NifSkinData
{
	struct Weight
	{
		uint16_t vertex = 0;
		float weight = 0.0f;
	};
	struct Bone
	{
		// from the mesh to the bone, in the pose in which they were connected
		NifTransform transform;
		std::vector<Weight> weights;
	};

	NifTransform transform;
	// as in the NifSkin
	std::vector<Bone> bones;
};

struct NifTexturing : NifObject
{
	struct Map
	{
		// a NifTexture
		uint32_t texture = no_block;
		uint16_t flags = 0;

		uint32_t get_uv_set() const { return flags & 0xff; }
		bool clamps_u() const { return !(flags & 0x2000); }
		bool clamps_v() const { return !(flags & 0x1000); }
	};

	std::optional<Map> base;
	std::optional<Map> dark;
	std::optional<Map> detail;
	// how much light it reflects directly
	std::optional<Map> gloss;
	std::optional<Map> glow;
	std::optional<Map> normal;
	std::optional<Map> parallax;
	std::vector<Map> decals;
	// what the original's shaders use besides
	std::vector<std::optional<Map>> shader_maps;
};

struct NifTexture : NifObject
{
	// empty if the texture is in the same file
	std::string file_name;
	// a NifPixels, or no_block
	uint32_t pixels = no_block;
};

struct NifPixels
{
	enum class Format
	{
		Rgb,
		Rgba,
		Bc1,
		Bc2,
		Bc3
	};
	struct Level
	{
		uint32_t width = 0;
		uint32_t height = 0;
		// in the data of a face; what is there is as large as the level needs
		std::size_t offset = 0;
		std::size_t byte_size = 0;
	};

	Format format = Format::Rgba;
	// each half the size of the one before
	std::vector<Level> levels;
	// 1, or 6 for a cube
	uint32_t face_count = 1;
	std::vector<std::byte> data;

	std::span<const std::byte> get_level(uint32_t face, const Level& level) const { return std::span(data).subspan(data.size() / face_count * face + level.offset, level.byte_size); }
};

struct NifMaterial : NifObject
{
	Float3 ambient{};
	Float3 diffuse{};
	Float3 specular{};
	Float3 emissive{};
	float glossiness = 0.0f;
	float alpha = 1.0f;
};

struct NifAlpha : NifObject
{
	uint16_t flags = 0;
	uint8_t threshold = 0;

	bool is_blended() const { return flags & 1; }
	// the part of the flags that tells how the color behind is used
	bool is_additive() const { return ((flags >> 5) & 15) == 0; }
	bool is_tested() const { return flags & 0x200; }
};

struct NifVertexColors : NifObject
{
	uint16_t flags = 0;

	// otherwise, the mesh may have colors, but they don't count
	bool are_used() const { return ((flags >> 4) & 3) != 0; }
};

struct NifSpecular : NifObject
{
	bool is_enabled = false;
};

struct NifStencil : NifObject
{
	uint16_t flags = 0;

	// 0 and 1 are the usual way: only triangles that face the camera
	bool is_two_sided() const { return ((flags >> 10) & 3) == 3; }
};

struct NifDepth : NifObject
{
	uint16_t flags = 0;

	bool is_tested() const { return flags & 1; }
	bool is_written() const { return flags & 2; }
};

struct NifExtraData
{
	std::string name;
	std::variant<bool, int32_t, float, Float4, std::string, std::vector<float>> value;
};

// how an animation has to be repeated
enum class NifCycle
{
	Loop,
	Reverse,
	Clamp
};

struct NifSequence
{
	struct Track
	{
		uint32_t interpolator = no_block;
		// what is animated, by name
		std::string node;
		std::string property_type;
		std::string controller_type;
		std::string controller_id;
		std::string interpolator_id;
	};

	std::string name;
	std::vector<Track> tracks;
	float weight = 1.0f;
	// a NifTextKeys
	uint32_t text_keys = no_block;
	NifCycle cycle = NifCycle::Loop;
	float frequency = 1.0f;
	float start_time = 0.0f;
	float stop_time = 0.0f;
	// the node whose movement is that of the whole character
	std::string movement_node;
};

struct NifTextKeys
{
	struct Key
	{
		float time = 0.0f;
		std::string text;
	};

	std::vector<Key> keys;
};

// A pose for all of an animation. What isn't there is left as it is.
struct NifPose
{
	std::optional<Float3> translation;
	// w, x, y, z
	std::optional<Float4> rotation;
	std::optional<float> scale;
};

struct NifTransformSpline
{
	// where the control points of one value start, and how to get it from them
	struct Curve
	{
		uint32_t first_point = 0;
		float offset = 0.0f;
		float half_range = 0.0f;
	};

	float start_time = 0.0f;
	float stop_time = 0.0f;
	// a NifSplinePoints
	uint32_t points = no_block;
	// a NifSplineBasis
	uint32_t basis = no_block;
	// for what has no curve
	NifPose pose;
	std::optional<Curve> translation;
	std::optional<Curve> rotation;
	std::optional<Curve> scale;
};

struct NifSplinePoints
{
	std::vector<int16_t> points;
};

struct NifSplineBasis
{
	uint32_t point_count = 0;
};

struct NifTransformInterpolator
{
	NifPose pose;
	// a NifTransformKeys, or no_block
	uint32_t keys = no_block;
};

struct NifTransformKeys
{
	enum class Kind : uint32_t
	{
		Linear = 1,
		Quadratic = 2,
		// tension, bias, continuity; read as linear
		Tbc = 3,
		Constant = 5
	};
	template<class T>
	struct Key
	{
		float time = 0.0f;
		T value{};
		// only quadratic ones
		T forward{};
		T backward{};
	};
	template<class T>
	struct Keys
	{
		Kind kind = Kind::Linear;
		std::vector<Key<T>> keys;
	};

	// w, x, y, z
	Keys<Float4> rotations;
	// if there are none: angles around the three axes
	std::array<Keys<float>, 3> angles;
	Keys<Float3> translations;
	Keys<float> scales;
};

// the root of the files of items and scenery
struct NifAsset
{
	uint32_t root = no_block;
	std::vector<uint32_t> others;
};

// the root of a file with a whole character
struct NifTemplate
{
	std::string name;
	// NifTemplateActor and so on
	std::vector<uint32_t> parts;
};

struct NifTemplateActor
{
	// of the file that tells which animations there are
	std::string name;
};

struct NifTemplateMesh
{
	std::string name;
	uint32_t root = no_block;
};

struct NifTemplateSkeleton
{
	std::string name;
	uint32_t root = no_block;
};

struct NifTemplateAnimations
{
	std::string name;
	// NifSequence
	std::vector<uint32_t> sequences;
};

using NifBlock = std::variant<std::monostate, NifNode, NifLodRanges, NifMesh, NifMeshData, NifSkin, NifSkinData, NifTexturing, NifTexture, NifPixels, NifMaterial, NifAlpha, NifVertexColors, NifSpecular, NifStencil, NifDepth, NifExtraData, NifSequence, NifTextKeys, NifTransformSpline, NifSplinePoints, NifSplineBasis, NifTransformInterpolator, NifTransformKeys, NifAsset, NifTemplate, NifTemplateActor, NifTemplateMesh, NifTemplateSkeleton, NifTemplateAnimations>;

struct NifFile
{
	// std::monostate for types that aren't supported
	std::vector<NifBlock> blocks;
	std::vector<uint32_t> roots;

	// nullptr if there is no such block, or one of another type
	template<class T>
	const T* find(uint32_t index) const
	{
		return index < blocks.size() ? std::get_if<T>(&blocks[index]) : nullptr;
	}
};

// Throws a FormatError if the data isn't valid. Blocks may still refer to blocks of the wrong type, or in a circle.
NifFile read_nif(std::span<const std::byte> data);
} // namespace formats
