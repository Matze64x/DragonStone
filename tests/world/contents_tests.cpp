#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "formats/archive_writer.hpp"
#include "formats/game_files.hpp"
#include "formats/xml_writer.hpp"
#include "world/characters.hpp"
#include "world/episode.hpp"
#include "world/items.hpp"

namespace
{
using Catch::Approx;
using Attributes = std::vector<std::pair<std::string, std::string>>;

std::string to_file(const TestElement& root)
{
	const std::vector<std::byte> data = make_xml_file(root);
	return {reinterpret_cast<const char*>(data.data()), data.size()};
}

TestElement make_element(const std::string& name, const Attributes& attributes, const std::vector<TestElement>& children = {})
{
	return {.name = name, .attributes = attributes, .children = children, .text = {}};
}

TestElement make_text(const std::string& name, const std::string& text)
{
	return {.name = name, .attributes = {}, .children = {}, .text = text};
}

TestElement make_vector(const std::string& x, const std::string& y, const std::string& z)
{
	return make_element("NiPoint3", {{"x", x}, {"y", y}, {"z", z}});
}

// a quarter turn around the third axis; the rows are stored from the last to the first one
TestElement make_quarter_turn()
{
	return make_element("NiMatrix3", {}, {make_vector("0", "0", "1"), make_vector("1", "0", "0"), make_vector("0", "-1", "0")});
}

// a file as it is in the directories for items and characters
std::string make_contents(const std::string& manager, const std::string& kind, const std::vector<Attributes>& all)
{
	std::vector<TestElement> elements;
	for (const Attributes& attributes : all) elements.push_back(make_element(kind, attributes, {make_quarter_turn(), make_vector("1", "2", "3")}));
	return to_file(make_element("root", {}, {make_element(manager, {}, elements)}));
}

const std::string episode_directory = "Episodes\\Episode_1_Extended\\";
} // namespace

TEST_CASE("levels have names in the data of an episode")
{
	CHECK(world::get_episode("World/BrokenValley_2/Main") == world::Episode::EgoDraconis);
	CHECK(world::get_episode("World/Exp_AlerothCity/Main") == world::Episode::FlamesOfVengeance);
	const world::LevelName tavern = world::split_level("World/BrokenValley_2/Subregions/Tavern");
	CHECK(tavern.region == "BrokenValley_2");
	CHECK(tavern.part == "Tavern");
	CHECK(world::make_level_directory(tavern.region, tavern.part) == "World/BrokenValley_2/Subregions/Tavern");
	CHECK(world::make_level_directory("DZ1", "Main") == "World/DZ1/Main");
	CHECK(world::split_level("").region.empty());
}

TEST_CASE("items come from both of their directories")
{
	const auto make_item = [](const std::string& name, const std::string& prototype, const std::string& region, const std::string& part) { return Attributes{{"PrototypeUUID", prototype}, {"UUID", name}, {"RegionName", region}, {"SubRegionName", part}, {"IsLocked", "1"}, {"TriggerUUID", "Cellar"}, {"ItemName", ""}}; };
	const TestElement prototypes = make_element("root", {}, {make_element("Items", {}, {make_element("Item", {{"UUID", "Gate"}, {"ItemType", "Door"}, {"VisualUUID", "GateVisual"}, {"Name", "Old gate"}})})});
	const TestElement visuals = make_element("root", {}, {make_element("Visuals", {}, {make_element("Visual", {{"UUID", "GateVisual"}, {"Folder", "Doors"}, {"NifFileName", "Gate"}})})});
	const TemporaryDirectory directory;
	const formats::GameFiles files({directory.write("a.dv2", make_archive({
		{episode_directory + "rpgstats_itemprototypes.xml", to_file(prototypes)},
		{episode_directory + "rpgstats_itemvisualprototypes.xml", to_file(visuals)},
		{episode_directory + "Items\\a.xml", make_contents("CRpgStats_V2_ItemManager", "Item", {make_item("Story", "Gate", "Valley", "Main"), make_item("Elsewhere", "Gate", "City", "Main")})},
		{episode_directory + "Regions\\Valley\\Items\\b.xml", make_contents("CRpgStats_V2_ItemManager", "Item", {make_item("Other", "Gate", "Valley", "Main"), make_item("Inside", "Gate", "Valley", "Tavern"), make_item("Broken", "Unknown", "Valley", "Main")})},
		{"Win32\\Items\\Doors\\Gate.item", "x"}
	}))});
	std::vector<std::string> problems;
	const std::vector<world::Item> items = world::load_items(files, world::Episode::EgoDraconis, "World/Valley/Main", problems);
	REQUIRE(items.size() == 2);
	CHECK(items[0].name == "Story");
	CHECK(items[1].name == "Other");
	CHECK(items[0].title == "Old gate");
	CHECK(items[0].destination == "Cellar");
	CHECK(items[0].is_locked);
	CHECK(items[0].model_file == "win32/items/doors/gate.item");
	CHECK(items[0].transform[3].z == 3.0f);
	CHECK(problems.size() == 1);
	CHECK(world::load_items(files, world::Episode::FlamesOfVengeance, "World/Valley/Main", problems).empty());
}

TEST_CASE("characters get what they don't have from their prototypes")
{
	const TestElement stats = make_element("BaseStats", {}, {make_element("Stat", {{"Type", "WalkingSpeed"}, {"Value", "1.5"}}), make_element("Stat", {{"Type", "RunningSpeed"}, {"Value", "5"}})});
	const TestElement guard = make_element("Character", {{"UUID", "Guard"}}, {stats, make_text("VisualUUID", "Soldier"), make_text("DefaultScript", "Stand.lua"), make_text("FactionName", "Good"), make_text("PhysicsPrototypeName", "Human")});
	const TestElement size = make_element("Physic", {{"Name", "Human"}}, {make_text("Height", "1.2"), make_text("Radius", "0.3")});
	const auto make_visual = [](const std::string& name, const std::string& file) { return make_element("Visual", {{"UUID", name}}, {make_text("TemplateName", file)}); };
	const auto make_character = [](const std::string& name, const std::string& prototype, const std::string& script, const std::string& visual, const std::string& visual_override) { return Attributes{{"PrototypeUUID", prototype}, {"UUID", name}, {"RegionName", "Valley"}, {"SubRegionName", "Main"}, {"Script", script}, {"Dialog", "Hello"}, {"Name", "Arnold"}, {"FreezePhysics", "0"}, {"VisualPrototypeUUID", visual}, {"VisualPrototypeUUIDOverride", visual_override}, {"CullingRange", "200"}}; };
	const TemporaryDirectory directory;
	const formats::GameFiles files({directory.write("a.dv2", make_archive({
		{episode_directory + "rpgstats_characterprototypes.xml", to_file(make_element("root", {}, {make_element("Characters", {}, {guard})}))},
		{episode_directory + "rpgstats_characterprototypes_visual.xml", to_file(make_element("root", {}, {make_element("Visuals", {}, {make_visual("Soldier", "M_Soldier"), make_visual("Farmer", "M_Farmer"), make_visual("Lost", "Nothing")})}))},
		{episode_directory + "rpgstats_characterphysicsprototypes.xml", to_file(make_element("root", {}, {make_element("CharacterPhysics", {}, {size})}))},
		{episode_directory + "Characters\\a.xml", make_contents("CRpgStats_V2_CharacterManager", "Character", {make_character("First", "Guard", "", "", ""), make_character("Second", "Guard", "Walk.lua", "Farmer", "Lost"), make_character("Third", "Guard", "", "Farmer", "Soldier"), make_character("Fourth", "Unknown", "", "", "")})},
		{"Win32\\Characters\\Templates\\M_Soldier.cat", "x"},
		{"Win32\\Characters\\Templates\\M_Farmer.cat", "x"}
	}))});
	std::vector<std::string> problems;
	const std::vector<world::Character> characters = world::load_characters(files, world::Episode::EgoDraconis, "World/Valley/Main", problems);
	REQUIRE(characters.size() == 3);
	CHECK(problems.size() == 1);
	const world::Character& first = characters[0];
	CHECK(first.script == "Stand.lua");
	CHECK(first.faction == "Good");
	CHECK(first.title == "Arnold");
	CHECK(first.dialog == "Hello");
	CHECK(first.model_file == "Win32/Characters/Templates/M_Soldier.cat");
	CHECK(first.walking_speed == 1.5f);
	CHECK(first.running_speed == 5.0f);
	CHECK(first.radius == Approx(0.3f));
	CHECK(first.height == Approx(1.8f));
	CHECK(first.max_distance == 200.0f);
	CHECK(first.position.y == 2.0f);
	CHECK(glm::length(first.direction) == Approx(1.0f));
	CHECK(first.direction.x == Approx(1.0f).margin(1e-5));
	CHECK(characters[1].script == "Walk.lua");
	// its own one has no file
	CHECK(characters[1].model_file == "Win32/Characters/Templates/M_Farmer.cat");
	CHECK(characters[2].model_file == "Win32/Characters/Templates/M_Soldier.cat");
}

TEST_CASE("points and paths are found by their names")
{
	const TestElement base = make_element("Trigger_base", {{"Region", "Valley"}, {"SubRegion", "Tavern"}});
	const auto make_trigger = [&](const std::string& name, const std::string& type) { return make_element("Trigger", {{"UUID", name}, {"Type", type}}, {make_element("Trigger", {}, {make_element("Trigger_Orientation", {}, {make_quarter_turn(), make_vector("1", "2", "3")}), base})}); };
	const TestElement triggers = make_element("root", {}, {make_element("CRpgStats_V2_TriggerManager", {}, {make_trigger("Entrance", "5"), make_trigger("Area", "1")})});
	const TestElement path = make_element("Path", {{"Name", "Patrol"}, {"Region", "Valley"}, {"SubRegion", "Main"}}, {make_element("WayPoint", {{"Name", "Gate"}}, {make_vector("1", "0", "0")}), make_element("WayPoint", {{"Name", "Tower"}}, {make_vector("2", "0", "0")})});
	const TemporaryDirectory directory;
	const formats::GameFiles files({directory.write("a.dv2", make_archive({
		{episode_directory + "Triggers\\a.xml", to_file(triggers)},
		{episode_directory + "Paths\\paths_v2.xml", to_file(make_element("root", {}, {make_element("CPathManager", {}, {path})}))}
	}))});
	const std::unordered_map<std::string, world::Point> points = world::load_points(files, world::Episode::EgoDraconis);
	REQUIRE(points.size() == 1);
	CHECK(points.at("Entrance").level_directory == "World/Valley/Subregions/Tavern");
	CHECK(points.at("Entrance").position.z == 3.0f);
	const std::unordered_map<std::string, world::Path> paths = world::load_paths(files, world::Episode::EgoDraconis);
	REQUIRE(paths.size() == 1);
	CHECK(paths.at("Patrol").level_directory == "World/Valley/Main");
	REQUIRE(paths.at("Patrol").waypoints.size() == 2);
	CHECK(paths.at("Patrol").waypoints[1].name == "Tower");
	CHECK(paths.at("Patrol").waypoints[1].position.x == 2.0f);
}
