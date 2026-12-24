#include <catch2/catch_test_macros.hpp>

#include "formats/byte_writer.hpp"
#include "formats/damage.hpp"
#include "formats/error.hpp"
#include "formats/nif.hpp"
#include "formats/nif_writer.hpp"

namespace
{
// a texture of 8 x 8 pixels in blocks of 8 bytes: 4 blocks, then 1, 1 and 1
std::vector<std::byte> make_texture_block(std::size_t level_count = 4, std::size_t second_width = 4)
{
	std::vector<std::byte> data;
	append_u32(data, 4);
	for (int i = 0; i < 55; i++) append_u8(data, 0);
	append_u32(data, nothing);
	append_u32(data, level_count);
	append_u32(data, 0);
	const std::vector<std::vector<std::size_t>> levels{{8, 8, 0}, {second_width, 4, 32}, {2, 2, 40}, {1, 1, 48}};
	for (std::size_t i = 0; i < level_count; i++)
	{
		for (const std::size_t value : levels[i]) append_u32(data, value);
	}
	append_u32(data, 56);
	append_u32(data, 56);
	append_u32(data, 1);
	append_u32(data, 4);
	for (std::size_t i = 0; i < 56; i++) append_u8(data, i);
	return data;
}

std::vector<std::byte> make_model()
{
	NifWriter writer;
	// the root comes first, but refers to what follows
	writer.add_node("Scene Root", {2, nothing});
	const uint32_t data = writer.add_square_data();
	writer.add_mesh("Square", data, nothing, {});
	writer.add("SomethingUnknown", to_bytes("whatever"));
	return writer.finish();
}
} // namespace

TEST_CASE("a model has nodes and meshes")
{
	const formats::NifFile file = formats::read_nif(make_model());
	REQUIRE(file.roots == std::vector<uint32_t>{0});
	const formats::NifNode* const root = file.find<formats::NifNode>(0);
	REQUIRE(root);
	CHECK(root->name == "Scene Root");
	CHECK(root->children == std::vector<uint32_t>{2, formats::no_block});
	const formats::NifMesh* const mesh = file.find<formats::NifMesh>(2);
	REQUIRE(mesh);
	const formats::NifMeshData* const data = file.find<formats::NifMeshData>(mesh->data);
	REQUIRE(data);
	CHECK(data->positions.size() == 4);
	CHECK(data->positions[2] == formats::Float3{10.0f, 10.0f, 0.0f});
	CHECK(data->tangents[0] == formats::Float3{1.0f, 0.0f, 0.0f});
	CHECK(data->colors.empty());
	REQUIRE(data->uv_sets.size() == 1);
	CHECK(data->uv_sets[0][3] == formats::Float2{0.25f, 0.75f});
	CHECK(data->triangles == std::vector<std::array<uint16_t, 3>>{{0, 1, 2}, {0, 2, 3}});
	CHECK(data->radius == 8.0f);
	// other types and missing blocks
	CHECK_FALSE(file.find<formats::NifMesh>(0));
	CHECK_FALSE(file.find<formats::NifMesh>(formats::no_block));
	CHECK(std::holds_alternative<std::monostate>(file.blocks[3]));
}

TEST_CASE("a texture has levels in blocks")
{
	const formats::NifFile file = formats::read_nif(make_gamebryo_file({{"NiPersistentSrcTextureRendererData", make_texture_block()}}));
	const formats::NifPixels* const pixels = file.find<formats::NifPixels>(0);
	REQUIRE(pixels);
	CHECK(pixels->format == formats::NifPixels::Format::Bc1);
	REQUIRE(pixels->levels.size() == 4);
	CHECK(pixels->get_level(0, pixels->levels[0]).size() == 32);
	CHECK(pixels->get_level(0, pixels->levels[3]).size() == 8);
	CHECK(pixels->get_level(0, pixels->levels[1])[0] == std::byte(32));
}

TEST_CASE("a texture whose levels don't fit together is rejected")
{
	CHECK_THROWS_AS(formats::read_nif(make_gamebryo_file({{"NiPersistentSrcTextureRendererData", make_texture_block(4, 8)}})), formats::FormatError);
	CHECK_THROWS_AS(formats::read_nif(make_gamebryo_file({{"NiPersistentSrcTextureRendererData", make_texture_block(0)}})), formats::FormatError);
}

TEST_CASE("a block with too much data is rejected")
{
	NifWriter writer;
	std::vector<std::byte> data;
	append_u32(data, 7);
	append_u32(data, 7);
	writer.add("NiBSplineBasisData", data);
	CHECK_THROWS_AS(formats::read_nif(writer.finish()), formats::FormatError);
}

TEST_CASE("a damaged model or texture is read or rejected, but nothing else happens")
{
	check_damaged(make_model(), [](std::span<const std::byte> data) { formats::read_nif(data); });
	check_damaged(make_gamebryo_file({{"NiPersistentSrcTextureRendererData", make_texture_block()}}), [](std::span<const std::byte> data) { formats::read_nif(data); });
}

TEST_CASE("particles have an emitter and what changes them")
{
	const auto begin_modifier = [](std::size_t order)
	{
		std::vector<std::byte> data;
		append_u32(data, nothing);
		append_u32(data, order);
		append_u32(data, nothing);
		append_u8(data, 1);
		return data;
	};
	std::vector<std::byte> emitter = begin_modifier(1000);
	append_f32(emitter, {5.0f, 1.0f, 0.0f, 0.5f, 0.0f, 3.0f, 1.0f, 1.0f, 1.0f, 1.0f, 100.0f, 25.0f, 3.0f, 0.5f});
	append_u32(emitter, nothing);
	append_f32(emitter, {10.0f, 20.0f, 0.0f});
	std::vector<std::byte> gravity = begin_modifier(4000);
	append_u32(gravity, nothing);
	append_f32(gravity, {0.0f, 0.0f, 1.0f, 0.0f, 135.0f});
	append_u32(gravity, 1);
	append_f32(gravity, {0.5f, 2.0f});
	std::vector<std::byte> color = begin_modifier(3000);
	append_u32(color, 3);
	std::vector<std::byte> keys;
	append_u32(keys, 2);
	append_u32(keys, 1);
	append_f32(keys, {0.0f, 1.0f, 0.5f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f});
	const std::vector<std::byte> data = make_gamebryo_file({{"NiPSysBoxEmitter", emitter}, {"NiPSysGravityModifier", gravity}, {"NiPSysColorModifier", color}, {"NiColorData", keys}});
	const formats::NifFile file = formats::read_nif(data);
	const formats::NifParticleModifier* const first = file.find<formats::NifParticleModifier>(0);
	REQUIRE(first);
	CHECK(first->order == 1000);
	const auto* const source = std::get_if<formats::NifParticleModifier::Emitter>(&first->what);
	REQUIRE(source);
	CHECK(source->radius == formats::Float2{100.0f, 25.0f});
	CHECK(source->size == formats::Float3{10.0f, 20.0f, 0.0f});
	const auto* const pull = std::get_if<formats::NifParticleModifier::Gravity>(&file.find<formats::NifParticleModifier>(1)->what);
	REQUIRE(pull);
	CHECK(pull->strength == 135.0f);
	CHECK(pull->is_spherical);
	const formats::NifColorKeys* const colors = file.find<formats::NifColorKeys>(3);
	REQUIRE(colors);
	REQUIRE(colors->keys.keys.size() == 2);
	CHECK(colors->keys.keys[1].value[3] == 1.0f);
	check_damaged(data, [](std::span<const std::byte> bytes) { formats::read_nif(bytes); });
}
