#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "formats/archive_writer.hpp"
#include "formats/byte_writer.hpp"
#include "formats/game_files.hpp"
#include "formats/nif_writer.hpp"
#include "formats/xml_writer.hpp"
#include "model/texture_cache.hpp"
#include "world/level.hpp"

namespace
{
using Catch::Approx;

std::string to_text(const std::vector<std::byte>& data)
{
	return {reinterpret_cast<const char*>(data.data()), data.size()};
}

TestElement make_vector(const std::string& name, const std::string& x, const std::string& y, const std::string& z)
{
	return {.name = name, .attributes = {{"x", x}, {"y", y}, {"z", z}}, .children = {}, .text = {}};
}

std::string make_square_file()
{
	NifWriter writer;
	writer.add_node("Scene Root", {1});
	writer.add_mesh("Square", 2, nothing, {});
	writer.add_square_data();
	return to_text(writer.finish());
}

// a quarter turn around the third axis; the rows are stored from the last to the first one
const TestElement quarter_turn{.name = "NiMatrix3", .attributes = {}, .children = {make_vector("NiPoint3", "0", "0", "1"), make_vector("NiPoint3", "1", "0", "0"), make_vector("NiPoint3", "0", "-1", "0")}, .text = {}};
} // namespace

TEST_CASE("what only blocks the way can't be seen, but what stops dragons glows")
{
	const auto make_prototype = [](const std::string& name) { return TestElement{.name = "sceneryitem", .attributes = {{"UUID", name}, {"NIFFile", "Assets\\Scenery\\" + name}}, .children = {{.name = "NXBFiles", .attributes = {}, .children = {{.name = "File", .attributes = {}, .children = {}, .text = {}}}, .text = {}}}, .text = {}}; };
	const auto make_file = [](const std::string& name, const std::string& scale) { return TestElement{.name = "NXBFile", .attributes = {{"NXBFile", "Assets\\Scenery\\" + name}, {"NXBScale", scale}}, .children = {}, .text = {}}; };
	const TestElement ivy{.name = "sceneryitem", .attributes = {{"UUID", "Ivy"}, {"NIFFile", "Assets\\Scenery\\Rock"}}, .children = {{.name = "NXBFiles", .attributes = {}, .children = {make_file("Ivy", "50"), make_file("P_FX\\P_FX_Emptyness", "120")}, .text = {}}}, .text = {}};
	const auto make_scenery = [](const std::string& prototype, const std::string& scale = "1") { return TestElement{.name = "Scenery", .attributes = {{"PrototypeUUID", prototype}, {"UUID", prototype}, {"Scale", scale}}, .children = {quarter_turn, make_vector("NiPoint3", "5", "6", "7")}, .text = {}}; };
	const TestElement prototypes{.name = "root", .attributes = {}, .children = {{.name = "scenery", .attributes = {}, .children = {make_prototype("Rock"), make_prototype("P_Gameplay_FloorBlocker"), make_prototype("P_Gameplay_AntiDragonDevice"), ivy}, .text = {}}}, .text = {}};
	const TestElement scenery{.name = "root", .attributes = {}, .children = {{.name = "CRpgStats_V2_SceneryManager", .attributes = {}, .children = {make_scenery("Rock"), make_scenery("P_Gameplay_FloorBlocker"), make_scenery("P_Gameplay_AntiDragonDevice"), make_scenery("Ivy"), make_scenery("Ivy", "0.6")}, .text = {}}}, .text = {}};
	const TemporaryDirectory directory;
	const formats::GameFiles files({directory.write("a.dv2", make_archive({
		{"World\\Test\\Main\\StaticMeshes.nif", make_square_file()},
		{"World\\Test\\Main\\scenery.xml", to_text(make_xml_file(scenery))},
		{"rpgstats_sceneryprototypes.xml", to_text(make_xml_file(prototypes))},
		{"Win32\\Scenery\\Scenery\\Rock.item", make_square_file()},
		{"Win32\\Scenery\\Scenery\\P_Gameplay_FloorBlocker.item", make_square_file()},
		{"Win32\\Scenery\\Scenery\\P_Gameplay_AntiDragonDevice.item", make_square_file()}
	}))});
	model::TextureCache textures(files);
	const world::Level level = world::load_level(files, {}, world::Episode::EgoDraconis, "World/Test/Main", textures);
	REQUIRE(level.placements.size() == 6);
	CHECK((level.placements[1].is_visible && level.placements[1].is_solid));
	CHECK((!level.placements[2].is_visible && level.placements[2].is_solid));
	CHECK((level.placements[3].is_visible && !level.placements[3].is_solid));
	// one can walk through the large one
	CHECK((level.placements[4].is_visible && !level.placements[4].is_solid));
	CHECK(level.placements[5].is_solid);
	CHECK(level.models[level.placements[3].model].meshes.at(0).material.is_force_field);
}

TEST_CASE("a level has its scene in meters and scenery at its places")
{
	const TestElement prototypes{.name = "root", .attributes = {}, .children = {{.name = "scenery", .attributes = {}, .children = {{.name = "sceneryitem", .attributes = {{"UUID", "Rock"}, {"CullDistance", "50"}, {"NIFFile", "Assets\\Scenery\\Rock"}}, .children = {}, .text = {}}, {.name = "sceneryitem", .attributes = {{"UUID", "Lost"}, {"NIFFile", "Assets\\Scenery\\Lost"}}, .children = {}, .text = {}}}, .text = {}}}, .text = {}};
	const auto make_scenery = [](const std::string& prototype) { return TestElement{.name = "Scenery", .attributes = {{"PrototypeUUID", prototype}, {"UUID", prototype + "_1"}, {"Scale", "2"}, {"CullingDistance", "0"}}, .children = {quarter_turn, make_vector("NiPoint3", "5", "6", "7")}, .text = {}}; };
	const TestElement scenery{.name = "root", .attributes = {}, .children = {{.name = "CRpgStats_V2_SceneryManager", .attributes = {}, .children = {make_scenery("Rock"), make_scenery("Lost"), make_scenery("Unknown")}, .text = {}}}, .text = {}};
	const TemporaryDirectory directory;
	const formats::GameFiles files({directory.write("a.dv2", make_archive({
		{"World\\Test\\Main\\StaticMeshes.nif", make_square_file()},
		{"World\\Test\\Main\\scenery.xml", to_text(make_xml_file(scenery))},
		{"rpgstats_sceneryprototypes.xml", to_text(make_xml_file(prototypes))},
		{"Win32\\Scenery\\Scenery\\Rock.item", make_square_file()}
	}))});
	CHECK(world::find_levels(files) == std::vector<std::string>{"World/Test/Main"});

	model::TextureCache textures(files);
	const world::Level level = world::load_level(files, {}, world::Episode::EgoDraconis, "World/Test/Main", textures);
	REQUIRE(level.placements.size() == 2);
	// the scene is in centimeters
	const glm::vec4 corner(10.0f, 0.0f, 0.0f, 1.0f);
	CHECK((level.placements[0].transform * corner).x == Approx(0.1f));
	const world::Placement& rock = level.placements[1];
	CHECK(rock.max_distance == 50.0f);
	const glm::vec4 place = rock.transform * corner;
	CHECK(place.x == Approx(5.0f).margin(1e-4));
	CHECK(place.y == Approx(26.0f));
	CHECK(place.z == Approx(7.0f));
	// one has no file, one has no prototype
	CHECK(level.problems.size() == 2);
	CHECK_THROWS_AS(world::load_level(files, {}, world::Episode::EgoDraconis, "World/Nowhere/Main", textures), std::runtime_error);
}
