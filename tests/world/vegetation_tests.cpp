#include <cmath>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "formats/archive_writer.hpp"
#include "formats/byte_writer.hpp"
#include "formats/game_files.hpp"
#include "formats/nif_writer.hpp"
#include "formats/spt.hpp"
#include "formats/spt_writer.hpp"
#include "formats/xml_writer.hpp"
#include "model/texture_cache.hpp"
#include "world/level.hpp"
#include "world/lighting.hpp"
#include "world/tree_builder.hpp"
#include "world/vegetation.hpp"

namespace
{
using Catch::Approx;

std::string to_text(const std::vector<std::byte>& data)
{
	return {reinterpret_cast<const char*>(data.data()), data.size()};
}

// a texture with one pixel, stored as a block of 4 x 4
std::string make_texture_file()
{
	std::vector<std::byte> data;
	append_u32(data, 6);
	for (int i = 0; i < 55; i++) append_u8(data, 0);
	append_u32(data, nothing);
	append_u32(data, 1);
	append_u32(data, 0);
	for (const std::size_t value : {1, 1, 0, 16, 16, 1, 4}) append_u32(data, value);
	for (int i = 0; i < 16; i++) append_u8(data, 255);
	return to_text(make_gamebryo_file({{"NiPersistentSrcTextureRendererData", data}}));
}

TestElement make_element(const std::string& name, std::vector<std::pair<std::string, std::string>> attributes, std::vector<TestElement> children = {})
{
	return {.name = name, .attributes = std::move(attributes), .children = std::move(children), .text = {}};
}

std::string make_xml(TestElement child)
{
	return to_text(make_xml_file(make_element("root", {}, {std::move(child)})));
}
} // namespace

TEST_CASE("the same seed grows the same tree, and another one a different tree")
{
	const TemporaryDirectory directory;
	const formats::GameFiles files({directory.write("a.dv2", make_archive({{"Win32\\Textures\\Bark.nif", make_texture_file()}, {"Win32\\Textures\\Test_CompositeMap_Diffuse.nif", make_texture_file()}}))});
	model::TextureCache textures(files);
	const formats::SptTree source = formats::read_spt(make_spt_file());
	const model::Model tree = world::build_tree(source, 10.0f, 1, textures);
	const model::Model same = world::build_tree(source, 10.0f, 1, textures);
	const model::Model other = world::build_tree(source, 10.0f, 2, textures);
	REQUIRE(tree.meshes.size() == 2);
	REQUIRE(same.meshes[1].vertices.size() == tree.meshes[1].vertices.size());
	bool is_same = true;
	bool is_different = other.meshes[1].vertices.size() != tree.meshes[1].vertices.size();
	for (std::size_t i = 0; i < tree.meshes[1].vertices.size(); i++)
	{
		is_same = is_same && tree.meshes[1].vertices[i].position == same.meshes[1].vertices[i].position;
		is_different = is_different || tree.meshes[1].vertices[i].position != other.meshes[1].vertices[i].position;
	}
	CHECK(is_same);
	CHECK(is_different);
	// the trunk is 8 meters high and starts at the ground, and all indices are valid
	const model::Bounds bounds = model::find_bounds(tree, tree.place_nodes(tree.get_poses()));
	CHECK(bounds.max.z > 7.0f);
	CHECK(bounds.max.z < 14.0f);
	for (const model::Mesh& mesh : tree.meshes)
	{
		for (const uint32_t index : mesh.indices) REQUIRE(index < mesh.vertices.size());
	}
}

TEST_CASE("grass grows where its map tells, on the ground")
{
	// one pixel with grass of the layer 2, at a height of -100 meters
	std::vector<std::byte> map(18, std::byte(0));
	const int16_t height = int16_t(-100.0f * 32768.0f / 1000.0f);
	for (int y = 0; y < 32; y++)
	{
		for (int x = 0; x < 32; x++)
		{
			const bool has_grass = x == 5 && y == 7;
			append_u8(map, has_grass ? uint8_t(uint16_t(height) >> 8) : 0);
			append_u8(map, has_grass ? 255 : 0);
			append_u8(map, has_grass ? 229 : 0);
			append_u8(map, has_grass ? uint8_t(uint16_t(height) & 255) : 0);
		}
	}
	NifWriter plants;
	plants.add_node("Scene Root", {1});
	plants.add_node("Grass.nif", {2});
	plants.add_mesh("Grass", 3, nothing, {});
	plants.add_square_data();
	const auto make_layer = [](const std::string& number) { return make_element("Layer", {{"iLayer", number}}, {make_element("Template", {{"sName", "T"}}, {make_element("TemplateEntries", {{"MinSize", "1"}, {"MaxSize", "1"}}, {make_element("TemplateEntry", {{"iInstanceCount", "1024"}, {"sTemplateDataName", "Grass"}})})})}); };
	const TemporaryDirectory directory;
	const formats::GameFiles files({directory.write("a.dv2", make_archive({
		{"World\\Test\\Main\\Vegetation.nif", to_text(plants.finish())},
		{"World\\Test\\Main\\vegetationtemplatedata.xml", make_xml(make_element("TemplateData", {{"sName", "Grass"}, {"sNifFile", "Grass.nif"}, {"fScale", "1"}}))},
		{"World\\Test\\Main\\vegetationtemplates.xml", make_xml(make_element("TemplateManager", {}, {make_layer("0"), make_layer("2")}))},
		{"World\\Test\\Main\\Vegetation\\VM_2_-1.tga", to_text(map)},
		{"World\\Test\\Main\\Vegetation\\VM_0_0.tga", "too short"}
	}))});
	model::TextureCache textures(files);
	world::Level level;
	level.name = "World/Test/Main";
	world::add_grass(files, textures, level);
	CHECK(level.problems.size() == 1);
	REQUIRE(level.grass.size() == 1);
	REQUIRE(level.grass[0].placements.size() == 1);
	// a cell reaches 16 meters to each side of its center
	const glm::vec4 place = level.grass[0].placements[0].transform[3];
	CHECK(place.x >= 2 * 32 - 16 + 5);
	CHECK(place.x <= 2 * 32 - 16 + 6);
	CHECK(place.y >= -32 - 16 + 7);
	CHECK(place.y <= -32 - 16 + 8);
	CHECK(place.z == Approx(-100.0f).margin(0.05));
}

TEST_CASE("a level has a sun and lamps for a time of the day")
{
	const auto make_light = [](const std::string& is_active, const std::string& brightness) { return make_element("light", {{"m_bActive", is_active}}, {make_element("GBLight", {{"dimmer", brightness}}, {make_element("translate", {{"x", "1"}, {"y", "2"}, {"z", "3"}}), make_element("diffuse_color", {{"r", "1"}, {"g", "0"}, {"b", "0"}})})}); };
	const auto make_lamp = [&](const std::string& is_active) { return make_element("pointer", {}, {make_element("point_light", {{"m_fMaxAttenuationRadius", "8"}, {"m_fMinAttenuationRadius", "2"}}, {make_light(is_active, "1")})}); };
	const TestElement manager = make_element("light_manager", {}, {make_element("Lights", {}, {make_lamp("1"), make_lamp("0")}), make_element("Sun", {}, {make_element("dir_light", {{"angle_y", "-1.5707963"}, {"angle_z", "0"}}, {make_light("1", "0.5")})})});
	const TemporaryDirectory directory;
	const formats::GameFiles files({directory.write("a.dv2", make_archive({{"World\\Test\\Main\\Lights\\Night\\lights.xml", make_xml(manager)}, {"World\\Test\\Main\\Lights\\Day\\lights.xml", make_xml(manager)}}))});
	CHECK(world::find_lightings(files, "World/Test/Main") == std::vector<std::string>{"Day", "Night"});
	CHECK(world::find_lightings(files, "World/Test").empty());
	model::TextureCache textures(files);
	const world::Lighting lighting = world::load_lighting(files, "World/Test/Main", "Night", textures);
	CHECK(lighting.sun_direction.z == Approx(1.0f));
	CHECK(lighting.sun_color.r > 0.0f);
	CHECK(lighting.sun_color.g == 0.0f);
	// the second one is switched off, but the story may switch it on
	REQUIRE(lighting.lamps.size() == 2);
	CHECK(lighting.lamps[0].is_on);
	CHECK_FALSE(lighting.lamps[1].is_on);
	CHECK(lighting.lamps[0].position == glm::vec3(1.0f, 2.0f, 3.0f));
	CHECK(lighting.lamps[0].outer_radius == 8.0f);
	CHECK(lighting.lamps[0].color.r > lighting.sun_color.r / 10.0f);
	CHECK_FALSE(lighting.sky);
}
