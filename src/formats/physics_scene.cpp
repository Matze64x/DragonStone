#include "formats/physics_scene.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <optional>
#include <unordered_map>

#include "formats/byte_reader.hpp"
#include "formats/error.hpp"

namespace formats
{
namespace
{
// each part begins with these two, and its kind and version between them
constexpr uint32_t part_start = 0x00abcdef;
constexpr uint32_t part_header_end = 0x01234567;

enum PartKind : uint32_t
{
	TriangleMeshPart = 9,
	MeshShapePart = 39,
	BodyPart = 42
};

std::string read_name(ByteReader& reader)
{
	const std::string name(reader.read_string());
	reader.read_u8();
	return name;
}

PhysicsScene::Mesh read_mesh(ByteReader& reader)
{
	constexpr std::string_view mark = "NXS\x01MESH";
	// how the triangles are stored
	constexpr uint32_t has_byte_indices = 8;
	constexpr uint32_t has_short_indices = 16;
	PhysicsScene::Mesh mesh{.name = read_name(reader), .vertices = {}, .indices = {}};
	// numbers about its mass
	reader.read_bytes(40);
	while (reader.read_characters(1) != mark.substr(0, 1)) {}
	if (reader.read_characters(mark.size() - 1) != mark.substr(1)) throw FormatError(std::format("The mesh {} has unknown contents", mesh.name));
	reader.read_u32();
	const uint32_t flags = reader.read_u32();
	reader.read_bytes(12);
	const uint32_t vertex_count = reader.read_u32();
	const uint32_t triangle_count = reader.read_u32();
	if (vertex_count > reader.get_remaining() / 12) throw FormatError("A solid mesh has more vertices than data");
	mesh.vertices.resize(vertex_count);
	for (std::array<float, 3>& vertex : mesh.vertices)
	{
		for (float& coordinate : vertex)
		{
			coordinate = reader.read_f32();
			if (!std::isfinite(coordinate)) throw FormatError("A solid mesh has a vertex without a place");
		}
	}
	const std::size_t index_size = (flags & has_byte_indices) != 0 ? 1 : (flags & has_short_indices) != 0 ? 2 : 4;
	if (triangle_count > reader.get_remaining() / (3 * index_size)) throw FormatError("A solid mesh has more triangles than data");
	mesh.indices.resize(std::size_t(triangle_count) * 3);
	for (uint32_t& index : mesh.indices)
	{
		index = index_size == 1 ? reader.read_u8() : index_size == 2 ? reader.read_u16() : reader.read_u32();
		if (index >= vertex_count) throw FormatError("A solid mesh uses a vertex that doesn't exist");
	}
	return mesh;
}
} // namespace

PhysicsScene read_physics_scene(std::span<const std::byte> data)
{
	constexpr std::string_view mark = "NXUSTREAM";
	constexpr std::size_t header_size = 4 * sizeof(uint32_t);
	if (ByteReader(data).read_characters(mark.size()) != mark) throw FormatError("This isn't a scene for physics");
	PhysicsScene scene;
	std::unordered_map<std::string, std::size_t> numbers;
	// The parts are within each other, but which ones there are is enough.
	for (std::size_t offset = 0; offset + header_size <= data.size(); offset++)
	{
		if (data[offset] != std::byte(part_start & 0xff)) continue;
		ByteReader reader(data.subspan(offset));
		if (reader.read_u32() != part_start) continue;
		const uint32_t kind = reader.read_u32();
		reader.read_u32();
		if (reader.read_u32() != part_header_end) continue;
		switch (kind)
		{
			case TriangleMeshPart:
			{
				PhysicsScene::Mesh mesh = read_mesh(reader);
				numbers.try_emplace(mesh.name, scene.meshes.size());
				scene.meshes.push_back(std::move(mesh));
				break;
			}
			case BodyPart:
			{
				read_name(reader);
				reader.read_bytes(8);
				PhysicsScene::Body body{.name = read_name(reader), .transform = {}, .meshes = {}};
				for (float& value : body.transform)
				{
					value = reader.read_f32();
					if (!std::isfinite(value)) throw FormatError(std::format("The solid {} has no place", body.name));
				}
				scene.bodies.push_back(std::move(body));
				break;
			}
			case MeshShapePart:
			{
				const auto mesh = numbers.find(read_name(reader));
				if (mesh != numbers.end() && !scene.bodies.empty()) scene.bodies.back().meshes.push_back(mesh->second);
				break;
			}
			default: break;
		}
		offset += header_size - 1;
	}
	return scene;
}
} // namespace formats
