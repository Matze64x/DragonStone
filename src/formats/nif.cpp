#include "formats/nif.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <string_view>
#include <unordered_map>
#include <utility>

#include "formats/byte_reader.hpp"
#include "formats/error.hpp"
#include "formats/gamebryo_file.hpp"

namespace formats
{
namespace
{
// marks values and curves that aren't there
constexpr float missing_value = -3.402823466e+38f;
constexpr uint32_t missing_curve = 0xffff;
constexpr uint32_t min_larian_version = 0x20000;

class BlockReader
{
public:
	BlockReader(const GamebryoFile& file, std::span<const std::byte> data) : reader(data), file(file) {}

	uint8_t read_u8() { return reader.read_u8(); }
	uint16_t read_u16() { return reader.read_u16(); }
	uint32_t read_u32() { return reader.read_u32(); }
	bool read_bool() { return reader.read_u8() != 0; }
	float read_float() { return reader.read_f32(); }
	uint32_t read_count(std::size_t min_byte_size) { return reader.read_count(min_byte_size); }
	std::span<const std::byte> read_bytes(std::size_t count) { return reader.read_bytes(count); }
	std::size_t get_remaining() const { return reader.get_remaining(); }
	// some of the files are older than Larian's changes to the format
	bool has_larian_format() const { return file.user_version >= min_larian_version; }

	template<std::size_t N>
	std::array<float, N> read_floats()
	{
		std::array<float, N> values;
		for (float& value : values) value = read_float();
		return values;
	}

	template<std::size_t N>
	std::vector<std::array<float, N>> read_vectors(std::size_t count)
	{
		if (count > reader.get_remaining() / (N * sizeof(float))) throw FormatError("A mesh has more vertices than data");
		std::vector<std::array<float, N>> vectors(count);
		for (std::array<float, N>& vector : vectors)
		{
			vector = read_floats<N>();
			if (!std::ranges::all_of(vector, [](float value) { return std::isfinite(value); })) throw FormatError("A mesh has a vertex without a place");
		}
		return vectors;
	}

	// Some meshes have directions that are not numbers, where triangles have no area. They get any other one.
	std::vector<Float3> read_directions(std::size_t count)
	{
		if (count > reader.get_remaining() / sizeof(Float3)) throw FormatError("A mesh has more vertices than data");
		std::vector<Float3> directions(count);
		for (Float3& direction : directions)
		{
			direction = read_floats<3>();
			if (!std::ranges::all_of(direction, [](float value) { return std::isfinite(value); })) direction = {0.0f, 0.0f, 1.0f};
		}
		return directions;
	}

	std::string read_string()
	{
		const uint32_t index = read_u32();
		if (index == no_block) return {};
		if (index >= file.strings.size()) throw FormatError(std::format("A block uses the string {} of {}", index, file.strings.size()));
		return std::string(file.strings[index]);
	}

	uint32_t read_reference()
	{
		const uint32_t index = read_u32();
		if (index != no_block && index >= file.blocks.size()) throw FormatError(std::format("A block refers to the block {} of {}", index, file.blocks.size()));
		return index;
	}

	std::vector<uint32_t> read_references()
	{
		std::vector<uint32_t> references(read_count(sizeof(uint32_t)));
		for (uint32_t& reference : references) reference = read_reference();
		return references;
	}

	void read_object(NifObject& object)
	{
		object.name = read_string();
		object.extra_data = read_references();
		object.controller = read_reference();
	}

	void read_placed(NifPlaced& object)
	{
		read_object(object);
		object.flags = read_u16();
		object.transform.translation = read_floats<3>();
		object.transform.rotation = read_floats<9>();
		object.transform.scale = read_float();
		object.properties = read_references();
		// for collisions
		read_reference();
	}

	NifTransform read_transform()
	{
		NifTransform transform;
		transform.rotation = read_floats<9>();
		transform.translation = read_floats<3>();
		transform.scale = read_float();
		return transform;
	}

	void read_bounds(Float3& center, float& radius)
	{
		center = read_floats<3>();
		radius = read_float();
		// a box, with a count of its corners
		if (has_larian_format()) read_bytes(sizeof(uint16_t) + 6 * sizeof(float));
	}

	NifPose read_pose()
	{
		NifPose pose;
		const Float3 translation = read_floats<3>();
		const Float4 rotation = read_floats<4>();
		const float scale = read_float();
		if (translation[0] != missing_value) pose.translation = translation;
		if (rotation[0] != missing_value) pose.rotation = rotation;
		if (scale != missing_value) pose.scale = scale;
		return pose;
	}

private:
	ByteReader reader;
	const GamebryoFile& file;
};

NifNode read_node(BlockReader& reader)
{
	NifNode node;
	reader.read_placed(node);
	node.children = reader.read_references();
	// effects
	reader.read_references();
	return node;
}

NifNode read_billboard_node(BlockReader& reader)
{
	NifNode node = read_node(reader);
	node.kind = NifNode::Kind::Billboard;
	// which axes it turns around
	reader.read_u16();
	return node;
}

NifNode read_room(BlockReader& reader)
{
	NifNode node = read_node(reader);
	// its walls, the portals that lead in and out, and what is in it, which are among the children as well
	reader.read_bytes(std::size_t(reader.read_count(4 * sizeof(float))) * 4 * sizeof(float));
	for (int i = 0; i < 3; i++) reader.read_references();
	return node;
}

NifNode read_room_group(BlockReader& reader)
{
	NifNode node = read_node(reader);
	// what is outside of all rooms, and the rooms
	reader.read_reference();
	reader.read_references();
	return node;
}

NifNode read_sort_adjust_node(BlockReader& reader)
{
	NifNode node = read_node(reader);
	// the order in which the original draws what is below
	reader.read_u32();
	return node;
}

NifNode read_lod_node(BlockReader& reader)
{
	NifNode node = read_node(reader);
	node.kind = NifNode::Kind::Lod;
	// flags and the child that was shown when it was saved
	reader.read_u16();
	reader.read_u32();
	node.lod_ranges = reader.read_reference();
	return node;
}

NifLodRanges read_lod_ranges(BlockReader& reader)
{
	NifLodRanges lod;
	lod.center = reader.read_floats<3>();
	lod.ranges.resize(reader.read_count(2 * sizeof(float)));
	for (NifLodRanges::Range& range : lod.ranges)
	{
		range.near_distance = reader.read_float();
		range.far_distance = reader.read_float();
	}
	return lod;
}

NifMesh read_mesh(BlockReader& reader)
{
	NifMesh mesh;
	reader.read_placed(mesh);
	mesh.data = reader.read_reference();
	mesh.skin = reader.read_reference();
	std::vector<std::string> materials(reader.read_count(2 * sizeof(uint32_t)));
	for (std::string& material : materials) material = reader.read_string();
	// extra data of each
	reader.read_bytes(materials.size() * sizeof(uint32_t));
	const uint32_t active_material = reader.read_u32();
	if (active_material < materials.size()) mesh.material_name = materials[active_material];
	reader.read_bool();
	return mesh;
}

NifMeshData read_mesh_data(BlockReader& reader)
{
	NifMeshData mesh;
	reader.read_u32();
	const uint16_t vertex_count = reader.read_u16();
	reader.read_u16();
	if (reader.read_bool()) mesh.positions = reader.read_vectors<3>(vertex_count);
	const uint16_t flags = reader.read_u16();
	constexpr uint16_t uv_set_count_mask = 0x3f;
	constexpr uint16_t has_tangents = 0x1000;
	if (reader.read_bool())
	{
		mesh.normals = reader.read_directions(vertex_count);
		if (flags & has_tangents)
		{
			mesh.tangents = reader.read_directions(vertex_count);
			mesh.bitangents = reader.read_directions(vertex_count);
		}
	}
	// a number for each vertex whose meaning isn't known
	if (reader.has_larian_format() && reader.read_bool()) reader.read_bytes(std::size_t(vertex_count) * sizeof(float));
	reader.read_bounds(mesh.center, mesh.radius);
	if (reader.read_bool()) mesh.colors = reader.read_vectors<4>(vertex_count);
	mesh.uv_sets.resize(flags & uv_set_count_mask);
	for (std::vector<Float2>& uv_set : mesh.uv_sets) uv_set = reader.read_vectors<2>(vertex_count);
	// whether the mesh may change, and more data
	reader.read_u16();
	reader.read_reference();

	const uint16_t triangle_count = reader.read_u16();
	reader.read_u32();
	if (reader.read_bool())
	{
		if (triangle_count > reader.get_remaining() / (3 * sizeof(uint16_t))) throw FormatError("A mesh has more triangles than data");
		mesh.triangles.resize(triangle_count);
		for (std::array<uint16_t, 3>& triangle : mesh.triangles)
		{
			for (uint16_t& index : triangle)
			{
				index = reader.read_u16();
				if (index >= mesh.positions.size()) throw FormatError(std::format("A triangle uses the vertex {} of {}", index, mesh.positions.size()));
			}
		}
	}
	// groups of vertices at the same place
	const uint16_t group_count = reader.read_u16();
	for (uint32_t i = 0; i < group_count; i++) reader.read_bytes(std::size_t(reader.read_u16()) * sizeof(uint16_t));
	return mesh;
}

NifSkin read_skin(BlockReader& reader)
{
	NifSkin skin;
	skin.data = reader.read_reference();
	// the same weights again, sorted for old graphics cards
	reader.read_reference();
	skin.root = reader.read_reference();
	skin.bones = reader.read_references();
	return skin;
}

NifSkinData read_skin_data(BlockReader& reader)
{
	constexpr std::size_t min_bone_byte_size = 70;
	NifSkinData skin;
	skin.transform = reader.read_transform();
	skin.bones.resize(reader.read_count(min_bone_byte_size));
	const bool has_weights = reader.read_bool();
	for (NifSkinData::Bone& bone : skin.bones)
	{
		bone.transform = reader.read_transform();
		Float3 center;
		float radius = 0.0f;
		reader.read_bounds(center, radius);
		const uint16_t count = reader.read_u16();
		if (!has_weights) continue;
		bone.weights.resize(count);
		for (NifSkinData::Weight& weight : bone.weights)
		{
			weight.vertex = reader.read_u16();
			weight.weight = reader.read_float();
		}
	}
	return skin;
}

NifTexturing::Map read_texture_map(BlockReader& reader)
{
	NifTexturing::Map map;
	map.texture = reader.read_reference();
	map.flags = reader.read_u16();
	if (!reader.read_bool()) return map;
	map.offset = reader.read_floats<2>();
	map.scale = reader.read_floats<2>();
	map.angle = reader.read_float();
	// the order of these steps, which hardly matters
	reader.read_u32();
	map.center = reader.read_floats<2>();
	return map;
}

NifTexturing read_texturing(BlockReader& reader)
{
	NifTexturing texturing;
	reader.read_object(texturing);
	reader.read_u16();
	const uint32_t map_count = reader.read_u32();
	const auto read_map = [&]() -> std::optional<NifTexturing::Map>
	{
		if (!reader.read_bool()) return std::nullopt;
		return read_texture_map(reader);
	};
	texturing.base = read_map();
	texturing.dark = read_map();
	texturing.detail = read_map();
	texturing.gloss = read_map();
	texturing.glow = read_map();
	// an old kind of normal map with six numbers of its own
	if (map_count > 5 && read_map()) reader.read_bytes(6 * sizeof(float));
	if (map_count > 6) texturing.normal = read_map();
	if (map_count > 7)
	{
		texturing.parallax = read_map();
		if (texturing.parallax) reader.read_float();
	}
	constexpr uint32_t first_decal = 8;
	constexpr uint32_t max_map_count = 12;
	for (uint32_t i = first_decal; i < std::min(map_count, max_map_count); i++)
	{
		if (const std::optional<NifTexturing::Map> decal = read_map()) texturing.decals.push_back(*decal);
	}
	texturing.shader_maps.resize(reader.read_count(1));
	for (std::optional<NifTexturing::Map>& map : texturing.shader_maps)
	{
		map = read_map();
		if (map) reader.read_u32();
	}
	return texturing;
}

NifTexture read_texture(BlockReader& reader)
{
	NifTexture texture;
	reader.read_object(texture);
	const bool is_external = reader.read_u8() != 0;
	std::string file_name = reader.read_string();
	// the name is only information if the pixels are here
	if (is_external) texture.file_name = std::move(file_name);
	texture.pixels = reader.read_reference();
	// preferred formats and three flags
	reader.read_bytes(3 * sizeof(uint32_t) + 3);
	return texture;
}

std::size_t get_level_byte_size(NifPixels::Format format, uint32_t width, uint32_t height)
{
	const std::size_t block_count = (std::size_t(width) + 3) / 4 * ((std::size_t(height) + 3) / 4);
	switch (format)
	{
		case NifPixels::Format::Rgb: return std::size_t(width) * height * 3;
		case NifPixels::Format::Rgba: return std::size_t(width) * height * 4;
		case NifPixels::Format::Bc1: return block_count * 8;
		case NifPixels::Format::Bc2:
		case NifPixels::Format::Bc3: return block_count * 16;
	}
	std::unreachable();
}

NifPixels read_pixels(BlockReader& reader, bool is_padded)
{
	NifPixels pixels;
	switch (const uint32_t format = reader.read_u32())
	{
		case 0: pixels.format = NifPixels::Format::Rgb; break;
		case 1: pixels.format = NifPixels::Format::Rgba; break;
		case 4: pixels.format = NifPixels::Format::Bc1; break;
		case 5: pixels.format = NifPixels::Format::Bc2; break;
		case 6: pixels.format = NifPixels::Format::Bc3; break;
		default: throw FormatError(std::format("A texture has the unknown format {}", format));
	}
	// what the format tells already: bits, two hints, flags, tiling, color space and four channels
	reader.read_bytes(1 + 4 + 4 + 1 + 4 + 1 + 4 * 10);
	// a palette
	reader.read_reference();
	const uint32_t level_count = reader.read_u32();
	reader.read_u32();
	if (level_count == 0 || level_count > 16) throw FormatError(std::format("A texture has {} levels", level_count));
	pixels.levels.resize(level_count);
	for (NifPixels::Level& level : pixels.levels)
	{
		level.width = reader.read_u32();
		level.height = reader.read_u32();
		level.offset = reader.read_u32();
	}
	const std::size_t face_byte_size = reader.read_u32();
	if (is_padded) reader.read_u32();
	pixels.face_count = reader.read_u32();
	if (is_padded) reader.read_u32();
	if (pixels.face_count != 1 && pixels.face_count != 6) throw FormatError(std::format("A texture has {} faces", pixels.face_count));

	constexpr uint32_t max_size = 16384;
	for (std::size_t i = 0; i < pixels.levels.size(); i++)
	{
		NifPixels::Level& level = pixels.levels[i];
		if (level.width == 0 || level.height == 0 || level.width > max_size || level.height > max_size) throw FormatError(std::format("A texture has the size {} x {}", level.width, level.height));
		if (level.width != std::max(pixels.levels[0].width >> i, 1u) || level.height != std::max(pixels.levels[0].height >> i, 1u)) throw FormatError("The levels of a texture don't get smaller by half");
		level.byte_size = get_level_byte_size(pixels.format, level.width, level.height);
		if (level.offset > face_byte_size || level.byte_size > face_byte_size - level.offset) throw FormatError("A level of a texture reaches past its end");
	}
	const std::span<const std::byte> data = reader.read_bytes(face_byte_size * pixels.face_count);
	pixels.data.assign(data.begin(), data.end());
	return pixels;
}

NifMaterial read_material(BlockReader& reader)
{
	NifMaterial material;
	reader.read_object(material);
	material.ambient = reader.read_floats<3>();
	material.diffuse = reader.read_floats<3>();
	material.specular = reader.read_floats<3>();
	material.emissive = reader.read_floats<3>();
	material.glossiness = reader.read_float();
	material.alpha = reader.read_float();
	return material;
}

NifAlpha read_alpha(BlockReader& reader)
{
	NifAlpha alpha;
	reader.read_object(alpha);
	alpha.flags = reader.read_u16();
	alpha.threshold = reader.read_u8();
	return alpha;
}

NifSpecular read_specular(BlockReader& reader)
{
	NifSpecular specular;
	reader.read_object(specular);
	specular.is_enabled = reader.read_u16() & 1;
	return specular;
}

NifStencil read_stencil(BlockReader& reader)
{
	NifStencil stencil;
	reader.read_object(stencil);
	stencil.flags = reader.read_u16();
	// a value to compare with, and a mask
	reader.read_bytes(2 * sizeof(uint32_t));
	return stencil;
}

// a property that only consists of flags
template<class T>
T read_flags(BlockReader& reader)
{
	T property;
	reader.read_object(property);
	property.flags = reader.read_u16();
	return property;
}

template<class ReadValue>
NifExtraData read_extra_data(BlockReader& reader, const ReadValue& read_value)
{
	NifExtraData data;
	data.name = reader.read_string();
	data.value = read_value();
	return data;
}

NifSequence read_sequence(BlockReader& reader)
{
	constexpr std::size_t track_byte_size = 28;
	NifSequence sequence;
	sequence.name = reader.read_string();
	if (reader.has_larian_format())
	{
		// never used
		reader.read_bytes(std::size_t(reader.read_count(sizeof(uint32_t))) * sizeof(uint32_t));
		reader.read_reference();
	}
	const uint32_t track_count = reader.read_u32();
	reader.read_u32();
	if (track_count > reader.get_remaining() / track_byte_size) throw FormatError("An animation has more tracks than data");
	sequence.tracks.resize(track_count);
	for (NifSequence::Track& track : sequence.tracks)
	{
		track.interpolator = reader.read_reference();
		reader.read_reference();
		track.node = reader.read_string();
		track.property_type = reader.read_string();
		track.controller_type = reader.read_string();
		track.controller_id = reader.read_string();
		track.interpolator_id = reader.read_string();
	}
	sequence.weight = reader.read_float();
	sequence.text_keys = reader.read_reference();
	const uint32_t cycle = reader.read_u32();
	if (cycle > uint32_t(NifCycle::Clamp)) throw FormatError(std::format("An animation has the unknown cycle {}", cycle));
	sequence.cycle = NifCycle(cycle);
	sequence.frequency = reader.read_float();
	sequence.start_time = reader.read_float();
	sequence.stop_time = reader.read_float();
	if (!std::isfinite(sequence.start_time) || !std::isfinite(sequence.stop_time)) throw FormatError("An animation has no start or end");
	// its manager
	reader.read_reference();
	sequence.movement_node = reader.read_string();
	// which directions are movements
	reader.read_u32();
	return sequence;
}

NifTextKeys read_text_keys(BlockReader& reader)
{
	NifTextKeys text;
	reader.read_string();
	text.keys.resize(reader.read_count(2 * sizeof(uint32_t)));
	for (NifTextKeys::Key& key : text.keys)
	{
		key.time = reader.read_float();
		key.text = reader.read_string();
	}
	return text;
}

NifTransformSpline read_transform_spline(BlockReader& reader)
{
	NifTransformSpline spline;
	spline.start_time = reader.read_float();
	spline.stop_time = reader.read_float();
	spline.points = reader.read_reference();
	spline.basis = reader.read_reference();
	spline.pose = reader.read_pose();
	const std::array<uint32_t, 3> first_points{reader.read_u32(), reader.read_u32(), reader.read_u32()};
	const std::array<std::optional<NifTransformSpline::Curve>*, 3> curves{&spline.translation, &spline.rotation, &spline.scale};
	for (std::size_t i = 0; i < curves.size(); i++)
	{
		const float offset = reader.read_float();
		const float half_range = reader.read_float();
		if (first_points[i] != missing_curve) *curves[i] = NifTransformSpline::Curve{first_points[i], offset, half_range};
	}
	return spline;
}

NifSplinePoints read_spline_points(BlockReader& reader)
{
	NifSplinePoints points;
	// those that aren't packed, which nothing in the game uses
	reader.read_bytes(std::size_t(reader.read_count(sizeof(float))) * sizeof(float));
	points.points.resize(reader.read_count(sizeof(int16_t)));
	for (int16_t& point : points.points) point = int16_t(reader.read_u16());
	return points;
}

template<class T>
NifTransformKeys::Keys<T> read_keys(BlockReader& reader, uint32_t count, uint32_t kind)
{
	using Kind = NifTransformKeys::Kind;
	constexpr std::size_t value_count = sizeof(T) / sizeof(float);
	const auto read_value = [&]
	{
		if constexpr (value_count == 1) return reader.read_float();
		else return reader.read_floats<value_count>();
	};
	if (kind < uint32_t(Kind::Linear) || kind > uint32_t(Kind::Constant) || kind == 4) throw FormatError(std::format("An animation has keys of the unknown kind {}", kind));
	if (count > reader.get_remaining() / sizeof(float)) throw FormatError("An animation has more keys than data");
	NifTransformKeys::Keys<T> keys{.kind = Kind(kind), .keys = std::vector<NifTransformKeys::Key<T>>(count)};
	for (NifTransformKeys::Key<T>& key : keys.keys)
	{
		key.time = reader.read_float();
		key.value = read_value();
		// rotations never have tangents
		if (keys.kind == Kind::Quadratic && value_count != 4)
		{
			key.forward = read_value();
			key.backward = read_value();
		}
		if (keys.kind == Kind::Tbc) reader.read_bytes(3 * sizeof(float));
	}
	return keys;
}

template<class T>
NifTransformKeys::Keys<T> read_key_group(BlockReader& reader)
{
	const uint32_t count = reader.read_u32();
	return count == 0 ? NifTransformKeys::Keys<T>() : read_keys<T>(reader, count, reader.read_u32());
}

NifTransformKeys read_transform_keys(BlockReader& reader)
{
	constexpr uint32_t separate_angles = 4;
	NifTransformKeys keys;
	if (const uint32_t count = reader.read_u32(); count > 0)
	{
		const uint32_t kind = reader.read_u32();
		if (kind != separate_angles) keys.rotations = read_keys<Float4>(reader, count, kind);
		else
		{
			for (NifTransformKeys::Keys<float>& angles : keys.angles) angles = read_key_group<float>(reader);
		}
	}
	keys.translations = read_key_group<Float3>(reader);
	keys.scales = read_key_group<float>(reader);
	return keys;
}

NifController read_controller(BlockReader& reader, NifController::Kind kind)
{
	using Kind = NifController::Kind;
	NifController controller{.kind = kind, .next = reader.read_reference()};
	controller.flags = reader.read_u16();
	controller.frequency = reader.read_float();
	controller.phase = reader.read_float();
	controller.start_time = reader.read_float();
	controller.stop_time = reader.read_float();
	// what it belongs to
	reader.read_reference();
	controller.interpolator = reader.read_reference();
	switch (kind)
	{
		case Kind::Emitter:
			controller.modifier = reader.read_string();
			controller.visibility = reader.read_reference();
			break;
		case Kind::ModifierActive:
		case Kind::GravityStrength: controller.modifier = reader.read_string(); break;
		case Kind::MaterialColor: controller.target = reader.read_u16(); break;
		case Kind::Transform:
		case Kind::Alpha: break;
		case Kind::TextureTransform:
			// whether it is one of the shader's
			reader.read_bool();
			controller.texture_slot = reader.read_u32();
			controller.target = reader.read_u32();
			break;
		case Kind::Flip:
			controller.texture_slot = reader.read_u32();
			controller.textures = reader.read_references();
			break;
	}
	return controller;
}

NifSwitchKeys read_switch_keys(BlockReader& reader)
{
	NifSwitchKeys keys;
	const uint32_t count = reader.read_u32();
	if (count == 0) return keys;
	reader.read_u32();
	if (count > reader.get_remaining() / 5) throw FormatError("An animation has more keys than data");
	keys.keys.resize(count);
	for (NifSwitchKeys::Key& key : keys.keys)
	{
		key.time = reader.read_float();
		key.value = reader.read_u8() != 0;
	}
	return keys;
}

NifNumberSpline read_number_spline(BlockReader& reader, std::size_t count)
{
	NifNumberSpline spline;
	spline.start_time = reader.read_float();
	spline.stop_time = reader.read_float();
	spline.points = reader.read_reference();
	spline.basis = reader.read_reference();
	for (std::size_t i = 0; i < count; i++) spline.value.push_back(reader.read_float());
	const uint32_t first_point = reader.read_u32();
	const float offset = reader.read_float();
	const float half_range = reader.read_float();
	if (first_point != missing_curve) spline.curve = NifTransformSpline::Curve{first_point, offset, half_range};
	return spline;
}

NifParticles read_particles(BlockReader& reader)
{
	NifParticles particles;
	reader.read_placed(particles);
	// the particles that there were when the file was made, and a skin
	reader.read_reference();
	reader.read_reference();
	const uint32_t material_count = reader.read_count(2 * sizeof(uint32_t));
	for (uint32_t i = 0; i < material_count; i++)
	{
		reader.read_string();
		reader.read_u32();
	}
	reader.read_u32();
	reader.read_bool();
	particles.is_in_world = reader.read_bool();
	particles.modifiers = reader.read_references();
	return particles;
}

NifParticleModifier read_modifier(BlockReader& reader)
{
	NifParticleModifier modifier{.name = reader.read_string(), .order = reader.read_u32()};
	reader.read_reference();
	modifier.is_active = reader.read_bool();
	return modifier;
}

NifParticleModifier read_emitter(BlockReader& reader, NifParticleModifier::Emitter::Shape shape)
{
	using Shape = NifParticleModifier::Emitter::Shape;
	NifParticleModifier modifier = read_modifier(reader);
	NifParticleModifier::Emitter emitter{.speed = reader.read_floats<2>(), .declination = reader.read_floats<2>(), .planar_angle = reader.read_floats<2>(), .color = reader.read_floats<4>(), .radius = reader.read_floats<2>(), .seconds = reader.read_floats<2>(), .shape = shape};
	if (shape == Shape::Mesh)
	{
		emitter.meshes = reader.read_references();
		// how they leave its surface
		reader.read_u32();
		reader.read_u32();
		reader.read_floats<3>();
	}
	else
	{
		emitter.object = reader.read_reference();
		const std::size_t count = shape == Shape::Box ? 3 : shape == Shape::Cylinder ? 2 : 1;
		for (std::size_t i = 0; i < count; i++) emitter.size[i] = reader.read_float();
	}
	modifier.what = std::move(emitter);
	return modifier;
}

NifParticleModifier read_other_modifier(BlockReader& reader, std::size_t rest_size)
{
	NifParticleModifier modifier = read_modifier(reader);
	reader.read_bytes(rest_size);
	return modifier;
}

NifParticleModifier read_grow_fade(BlockReader& reader)
{
	NifParticleModifier modifier = read_modifier(reader);
	NifParticleModifier::GrowFade change{.grow = reader.read_float()};
	// for which generation
	reader.read_u16();
	change.fade = reader.read_float();
	reader.read_u16();
	modifier.what = change;
	return modifier;
}

NifParticleModifier read_particle_rotation(BlockReader& reader)
{
	NifParticleModifier modifier = read_modifier(reader);
	modifier.what = NifParticleModifier::Rotation{.speed = reader.read_floats<2>(), .angle = reader.read_floats<2>(), .has_random_sign = reader.read_bool()};
	// around which axis; they always face the camera
	reader.read_bool();
	reader.read_floats<3>();
	return modifier;
}

NifParticleModifier read_gravity(BlockReader& reader)
{
	NifParticleModifier modifier = read_modifier(reader);
	NifParticleModifier::Gravity gravity{.object = reader.read_reference(), .axis = reader.read_floats<3>()};
	gravity.decay = reader.read_float();
	gravity.strength = reader.read_float();
	gravity.is_spherical = reader.read_u32() == 1;
	gravity.turbulence = reader.read_float();
	gravity.turbulence_scale = reader.read_float();
	modifier.what = gravity;
	return modifier;
}

NifParticleModifier read_drag(BlockReader& reader)
{
	NifParticleModifier modifier = read_modifier(reader);
	NifParticleModifier::Drag drag{.object = reader.read_reference(), .axis = reader.read_floats<3>()};
	drag.part = reader.read_float();
	drag.range = reader.read_float();
	drag.falloff = reader.read_float();
	modifier.what = drag;
	return modifier;
}

NifAsset read_asset(BlockReader& reader)
{
	NifAsset asset;
	asset.root = reader.read_reference();
	if (reader.read_bool()) reader.read_bytes(reader.read_u32());
	asset.others = reader.read_references();
	return asset;
}

std::string read_template_name(BlockReader& reader)
{
	// the kind of the part, which the type of the block tells as well, and a flag
	reader.read_u32();
	reader.read_u8();
	return reader.read_string();
}

NifTemplate read_template(BlockReader& reader)
{
	NifTemplate character{.name = read_template_name(reader), .parts = {}};
	// its bounds
	reader.read_reference();
	character.parts = reader.read_references();
	return character;
}

NifTemplateActor read_template_actor(BlockReader& reader)
{
	NifTemplateActor actor{.name = read_template_name(reader)};
	// the contents of that file
	reader.read_bytes(reader.read_u32());
	return actor;
}

NifTemplateMesh read_template_mesh(BlockReader& reader)
{
	std::string name = read_template_name(reader);
	reader.read_bool();
	return {.name = std::move(name), .root = reader.read_reference()};
}

NifTemplateSkeleton read_template_skeleton(BlockReader& reader)
{
	std::string name = read_template_name(reader);
	return {.name = std::move(name), .root = reader.read_reference()};
}

NifTemplateAnimations read_template_animations(BlockReader& reader)
{
	std::string name = read_template_name(reader);
	return {.name = std::move(name), .sequences = reader.read_references()};
}

using ReadBlock = NifBlock (*)(BlockReader& reader);

const std::unordered_map<std::string_view, ReadBlock> block_readers{
	{"NiNode", [](BlockReader& reader) -> NifBlock { return read_node(reader); }},
	{"NiBillboardNode", [](BlockReader& reader) -> NifBlock { return read_billboard_node(reader); }},
	{"NiSortAdjustNode", [](BlockReader& reader) -> NifBlock { return read_sort_adjust_node(reader); }},
	{"NiRoom", [](BlockReader& reader) -> NifBlock { return read_room(reader); }},
	{"NiRoomGroup", [](BlockReader& reader) -> NifBlock { return read_room_group(reader); }},
	{"NiLODNode", [](BlockReader& reader) -> NifBlock { return read_lod_node(reader); }},
	{"NiRangeLODData", [](BlockReader& reader) -> NifBlock { return read_lod_ranges(reader); }},
	{"NiTriShape", [](BlockReader& reader) -> NifBlock { return read_mesh(reader); }},
	{"NiTriShapeData", [](BlockReader& reader) -> NifBlock { return read_mesh_data(reader); }},
	{"NiSkinInstance", [](BlockReader& reader) -> NifBlock { return read_skin(reader); }},
	{"NiSkinData", [](BlockReader& reader) -> NifBlock { return read_skin_data(reader); }},
	{"NiTexturingProperty", [](BlockReader& reader) -> NifBlock { return read_texturing(reader); }},
	{"NiSourceTexture", [](BlockReader& reader) -> NifBlock { return read_texture(reader); }},
	{"NiPersistentSrcTextureRendererData", [](BlockReader& reader) -> NifBlock { return read_pixels(reader, true); }},
	{"NiPixelData", [](BlockReader& reader) -> NifBlock { return read_pixels(reader, false); }},
	{"NiMaterialProperty", [](BlockReader& reader) -> NifBlock { return read_material(reader); }},
	{"NiAlphaProperty", [](BlockReader& reader) -> NifBlock { return read_alpha(reader); }},
	{"NiVertexColorProperty", [](BlockReader& reader) -> NifBlock { return read_flags<NifVertexColors>(reader); }},
	{"NiSpecularProperty", [](BlockReader& reader) -> NifBlock { return read_specular(reader); }},
	{"NiStencilProperty", [](BlockReader& reader) -> NifBlock { return read_stencil(reader); }},
	{"NiZBufferProperty", [](BlockReader& reader) -> NifBlock { return read_flags<NifDepth>(reader); }},
	{"NiBooleanExtraData", [](BlockReader& reader) -> NifBlock { return read_extra_data(reader, [&] { return reader.read_bool(); }); }},
	{"NiIntegerExtraData", [](BlockReader& reader) -> NifBlock { return read_extra_data(reader, [&] { return int32_t(reader.read_u32()); }); }},
	{"NiFloatExtraData", [](BlockReader& reader) -> NifBlock { return read_extra_data(reader, [&] { return reader.read_float(); }); }},
	{"NiColorExtraData", [](BlockReader& reader) -> NifBlock { return read_extra_data(reader, [&] { return reader.read_floats<4>(); }); }},
	{"NiStringExtraData", [](BlockReader& reader) -> NifBlock { return read_extra_data(reader, [&] { return reader.read_string(); }); }},
	{"NiFloatsExtraData", [](BlockReader& reader) -> NifBlock
	{
		return read_extra_data(reader, [&]
		{
			std::vector<float> values(reader.read_count(sizeof(float)));
			for (float& value : values) value = reader.read_float();
			return values;
		});
	}},
	{"NiControllerSequence", [](BlockReader& reader) -> NifBlock { return read_sequence(reader); }},
	{"NiTextKeyExtraData", [](BlockReader& reader) -> NifBlock { return read_text_keys(reader); }},
	{"NiBSplineCompTransformInterpolator", [](BlockReader& reader) -> NifBlock { return read_transform_spline(reader); }},
	{"NiBSplineData", [](BlockReader& reader) -> NifBlock { return read_spline_points(reader); }},
	{"NiBSplineBasisData", [](BlockReader& reader) -> NifBlock { return NifSplineBasis{reader.read_u32()}; }},
	{"NiTransformInterpolator", [](BlockReader& reader) -> NifBlock
	{
		const NifPose pose = reader.read_pose();
		return NifTransformInterpolator{.pose = pose, .keys = reader.read_reference()};
	}},
	{"NiTransformData", [](BlockReader& reader) -> NifBlock { return read_transform_keys(reader); }},
	{"NiPSysEmitterCtlr", [](BlockReader& reader) -> NifBlock { return read_controller(reader, NifController::Kind::Emitter); }},
	{"NiPSysModifierActiveCtlr", [](BlockReader& reader) -> NifBlock { return read_controller(reader, NifController::Kind::ModifierActive); }},
	{"NiPSysGravityStrengthCtlr", [](BlockReader& reader) -> NifBlock { return read_controller(reader, NifController::Kind::GravityStrength); }},
	{"NiTransformController", [](BlockReader& reader) -> NifBlock { return read_controller(reader, NifController::Kind::Transform); }},
	{"NiMaterialColorController", [](BlockReader& reader) -> NifBlock { return read_controller(reader, NifController::Kind::MaterialColor); }},
	{"NiAlphaController", [](BlockReader& reader) -> NifBlock { return read_controller(reader, NifController::Kind::Alpha); }},
	{"NiTextureTransformController", [](BlockReader& reader) -> NifBlock { return read_controller(reader, NifController::Kind::TextureTransform); }},
	{"NiFlipController", [](BlockReader& reader) -> NifBlock { return read_controller(reader, NifController::Kind::Flip); }},
	{"NiFloatInterpolator", [](BlockReader& reader) -> NifBlock
	{
		NifNumberInterpolator interpolator{.value = reader.read_float()};
		interpolator.keys = reader.read_reference();
		return interpolator;
	}},
	{"NiBoolInterpolator", [](BlockReader& reader) -> NifBlock
	{
		NifSwitchInterpolator interpolator{.value = reader.read_u8() == 1};
		interpolator.keys = reader.read_reference();
		return interpolator;
	}},
	{"NiBoolTimelineInterpolator", [](BlockReader& reader) -> NifBlock
	{
		NifSwitchInterpolator interpolator{.value = reader.read_u8() == 1};
		interpolator.keys = reader.read_reference();
		return interpolator;
	}},
	{"NiPoint3Interpolator", [](BlockReader& reader) -> NifBlock
	{
		NifPointInterpolator interpolator{.value = reader.read_floats<3>()};
		interpolator.keys = reader.read_reference();
		return interpolator;
	}},
	{"NiFloatData", [](BlockReader& reader) -> NifBlock { return NifNumberKeys{read_key_group<float>(reader)}; }},
	{"NiPosData", [](BlockReader& reader) -> NifBlock { return NifPointKeys{read_key_group<Float3>(reader)}; }},
	{"NiColorData", [](BlockReader& reader) -> NifBlock { return NifColorKeys{read_key_group<Float4>(reader)}; }},
	{"NiBoolData", [](BlockReader& reader) -> NifBlock { return read_switch_keys(reader); }},
	{"NiBSplineCompFloatInterpolator", [](BlockReader& reader) -> NifBlock { return read_number_spline(reader, 1); }},
	{"NiBSplineCompPoint3Interpolator", [](BlockReader& reader) -> NifBlock { return read_number_spline(reader, 3); }},
	{"NiParticleSystem", [](BlockReader& reader) -> NifBlock { return read_particles(reader); }},
	{"NiPSysBoxEmitter", [](BlockReader& reader) -> NifBlock { return read_emitter(reader, NifParticleModifier::Emitter::Shape::Box); }},
	{"NiPSysCylinderEmitter", [](BlockReader& reader) -> NifBlock { return read_emitter(reader, NifParticleModifier::Emitter::Shape::Cylinder); }},
	{"NiPSysSphereEmitter", [](BlockReader& reader) -> NifBlock { return read_emitter(reader, NifParticleModifier::Emitter::Shape::Sphere); }},
	{"NiPSysMeshEmitter", [](BlockReader& reader) -> NifBlock { return read_emitter(reader, NifParticleModifier::Emitter::Shape::Mesh); }},
	{"NiPSysAgeDeathModifier", [](BlockReader& reader) -> NifBlock { return read_other_modifier(reader, 5); }},
	{"NiPSysSpawnModifier", [](BlockReader& reader) -> NifBlock { return read_other_modifier(reader, 26); }},
	{"NiPSysPositionModifier", [](BlockReader& reader) -> NifBlock { return read_other_modifier(reader, 0); }},
	{"NiPSysBoundUpdateModifier", [](BlockReader& reader) -> NifBlock { return read_other_modifier(reader, 2); }},
	{"NiPSysColorModifier", [](BlockReader& reader) -> NifBlock
	{
		NifParticleModifier modifier = read_modifier(reader);
		modifier.what = NifParticleModifier::Color{reader.read_reference()};
		return modifier;
	}},
	{"NiPSysGrowFadeModifier", [](BlockReader& reader) -> NifBlock { return read_grow_fade(reader); }},
	{"NiPSysRotationModifier", [](BlockReader& reader) -> NifBlock { return read_particle_rotation(reader); }},
	{"NiPSysGravityModifier", [](BlockReader& reader) -> NifBlock { return read_gravity(reader); }},
	{"NiPSysDragModifier", [](BlockReader& reader) -> NifBlock { return read_drag(reader); }},
	{"CStreamableAssetData", [](BlockReader& reader) -> NifBlock { return read_asset(reader); }},
	{"MdlMan::CModelTemplateDataEntry", [](BlockReader& reader) -> NifBlock { return read_template(reader); }},
	{"MdlMan::CAMDataEntry", [](BlockReader& reader) -> NifBlock { return read_template_actor(reader); }},
	{"MdlMan::CMeshDataEntry", [](BlockReader& reader) -> NifBlock { return read_template_mesh(reader); }},
	{"MdlMan::CSkeletonDataEntry", [](BlockReader& reader) -> NifBlock { return read_template_skeleton(reader); }},
	{"MdlMan::CAnimationDataEntry", [](BlockReader& reader) -> NifBlock { return read_template_animations(reader); }}
};
} // namespace

NifFile read_nif(std::span<const std::byte> data)
{
	const GamebryoFile file = read_gamebryo_file(data);
	NifFile nif;
	nif.roots = file.roots;
	nif.blocks.resize(file.blocks.size());
	for (std::size_t i = 0; i < file.blocks.size(); i++)
	{
		const GamebryoFile::Block& block = file.blocks[i];
		const auto read_block = block_readers.find(block.type);
		if (read_block == block_readers.end()) continue;
		try
		{
			BlockReader reader(file, block.data);
			nif.blocks[i] = read_block->second(reader);
			if (reader.get_remaining() > 0) throw FormatError(std::format("{} of {} bytes are left", reader.get_remaining(), block.data.size()));
		}
		catch (const FormatError& e)
		{
			throw FormatError(std::format("Block {} ({}): {}", i, block.type, e.what()));
		}
	}
	return nif;
}
} // namespace formats
