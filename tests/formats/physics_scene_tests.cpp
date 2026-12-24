#include <catch2/catch_test_macros.hpp>

#include "formats/byte_writer.hpp"
#include "formats/damage.hpp"
#include "formats/error.hpp"
#include "formats/physics_scene.hpp"

namespace
{
using Bytes = std::vector<std::byte>;

void append_part(Bytes& data, std::size_t kind)
{
	append_u32(data, 0x00abcdef);
	append_u32(data, kind);
	append_u32(data, 0);
	append_u32(data, 0x01234567);
}

void append_name(Bytes& data, std::string_view name)
{
	append_string(data, name);
	append_u8(data, 0);
}

// a triangle, and a body that has it twice
Bytes make_scene()
{
	Bytes data;
	append_text(data, "NXUSTREAM");
	append_part(data, 9);
	append_name(data, "TriangleMesh_0");
	append(data, Bytes(41));
	append_text(data, "NXS\x01MESH");
	append_u32(data, 1);
	append_u32(data, 8);
	append(data, Bytes(12));
	append_u32(data, 3);
	append_u32(data, 1);
	append_f32(data, {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f});
	for (const int index : {0, 1, 2}) append_u8(data, std::size_t(index));
	append_part(data, 42);
	append_name(data, "Actor_0");
	append(data, Bytes(8));
	append_name(data, "Wall");
	append_f32(data, {1.0f, 0.0f, 0.0f, 5.0f, 0.0f, 1.0f, 0.0f, 6.0f, 0.0f, 0.0f, 1.0f, 7.0f});
	for (int i = 0; i < 2; i++)
	{
		append_part(data, 39);
		append_name(data, "TriangleMesh_0");
	}
	return data;
}
} // namespace

TEST_CASE("a scene for physics has bodies with meshes")
{
	const Bytes data = make_scene();
	const formats::PhysicsScene scene = formats::read_physics_scene(data);
	REQUIRE(scene.meshes.size() == 1);
	CHECK(scene.meshes[0].vertices[2] == std::array<float, 3>{0.0f, 1.0f, 0.0f});
	CHECK(scene.meshes[0].indices == std::vector<uint32_t>{0, 1, 2});
	REQUIRE(scene.bodies.size() == 1);
	CHECK(scene.bodies[0].name == "Wall");
	CHECK(scene.bodies[0].transform[7] == 6.0f);
	CHECK(scene.bodies[0].meshes == std::vector<std::size_t>{0, 0});
	check_damaged(data, [](std::span<const std::byte> bytes) { formats::read_physics_scene(bytes); });
	CHECK_THROWS_AS(formats::read_physics_scene(to_bytes("something else")), formats::FormatError);
}
