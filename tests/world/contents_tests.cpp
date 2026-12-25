#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "formats/archive_writer.hpp"
#include "formats/error.hpp"
#include "formats/game_files.hpp"
#include "formats/xml_writer.hpp"
#include "world/characters.hpp"
#include "world/dialogs.hpp"
#include "world/effects.hpp"
#include "world/episode.hpp"
#include "world/factions.hpp"
#include "world/item_data.hpp"
#include "world/items.hpp"
#include "world/quests.hpp"
#include "world/skills.hpp"
#include "world/sounds.hpp"
#include "world/traps.hpp"
#include "world/triggers.hpp"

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
	const TestElement prototypes = make_element("root", {}, {make_element("Items", {}, {make_element("Item", {{"UUID", "Gate"}, {"ItemType", "Door"}, {"VisualUUID", "GateVisual"}})})});
	const TestElement names = make_element("root", {}, {make_element("names", {}, {make_element("name", {{"UUID", "gate"}, {"Name", "Old gate"}})})});
	const TestElement visuals = make_element("root", {}, {make_element("Visuals", {}, {make_element("Visual", {{"UUID", "GateVisual"}, {"Folder", "Doors"}, {"NifFileName", "Gate"}})})});
	const TemporaryDirectory directory;
	const formats::GameFiles files({directory.write("a.dv2", make_archive({
		{episode_directory + "rpgstats_itemprototypes.xml", to_file(prototypes)},
		{episode_directory + "rpgstats_itemprototypenames.xml", to_file(names)},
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
	CHECK(items[0].id == "story");
	CHECK(items[1].id == "world/valley/main/other");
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
	const TestElement guard = make_element("Character", {{"UUID", "Guard"}}, {stats, make_text("VisualUUID", "Soldier"), make_text("DefaultScript", "Stand.lua"), make_text("FactionName", "Good"), make_text("PhysicsPrototypeName", "Human"), make_text("InventoryPrototype", "Guards")});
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
	CHECK(first.inventory == "guards");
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

TEST_CASE("triggers are points or areas")
{
	const TestElement base = make_element("Trigger_base", {{"Region", "Valley"}, {"SubRegion", "Tavern"}});
	const auto make_trigger = [&](const std::string& name, const std::string& type, const TestElement& contents) { return make_element("Trigger", {{"UUID", name}, {"Type", type}}, {make_element("Trigger", {}, {contents, base})}); };
	std::vector<TestElement> corners;
	for (const auto& [x, y] : {std::pair("0", "0"), std::pair("4", "0"), std::pair("4", "2"), std::pair("2", "2"), std::pair("2", "4"), std::pair("0", "4")}) corners.push_back(make_element("AreaPoint", {}, {make_vector(x, y, "0")}));
	const TestElement area = make_element("Trigger_area", {}, {make_element("PolyArea", {{"Top", "3"}, {"Bottom", "-1"}}, {make_element("Points", {}, corners)})});
	const TestElement triggers = make_element("root", {}, {make_element("CRpgStats_V2_TriggerManager", {}, {make_trigger("Entrance", "5", make_element("Trigger_Orientation", {}, {make_quarter_turn(), make_vector("1", "2", "3")})), make_trigger("Start", "12", make_element("Trigger_PlayerSpawnPoint", {}, {make_quarter_turn(), make_vector("4", "5", "6")})), make_trigger("Box", "2", make_element("Trigger_Point", {}, {make_vector("7", "8", "9")})), make_trigger("Corner", "4", area), make_element("Trigger", {{"UUID", "Fire"}, {"Type", "10"}}, {make_element("Trigger", {}, {make_element("Trigger_EffectArea", {{"DamagePerTick", "10"}, {"TickInterval", "0.5"}, {"ExposureTime", "2"}}), area, base})}), make_trigger("Frog", "13", make_element("Trigger_PointSound", {}, {make_vector("7", "8", "9")}))})});
	const TemporaryDirectory directory;
	const formats::GameFiles files({directory.write("a.dv2", make_archive({{episode_directory + "Triggers\\a.xml", to_file(triggers)}}))});
	const world::Triggers loaded = world::load_triggers(files, world::Episode::EgoDraconis);
	REQUIRE(loaded.points.size() == 3);
	const world::Point& entrance = loaded.points.at("entrance");
	CHECK(entrance.level_directory == "World/Valley/Subregions/Tavern");
	CHECK(entrance.position.z == 3.0f);
	CHECK(entrance.direction.x == Approx(1.0f).margin(1e-5));
	CHECK_FALSE(entrance.is_beginning);
	CHECK(loaded.points.at("start").is_beginning);
	CHECK(loaded.points.at("box").position.x == 7.0f);
	REQUIRE(loaded.areas.size() == 2);
	const world::Area& fire = loaded.areas.at("fire");
	CHECK(fire.kind == world::Area::Kind::Damage);
	CHECK(fire.damage == Approx(20.0f));
	CHECK(fire.burn_seconds == Approx(2.0f));
	CHECK(loaded.areas.at("corner").damage == 0.0f);
	const world::Area& corner = loaded.areas.at("corner");
	CHECK(corner.kind == world::Area::Kind::Story);
	CHECK(corner.contains({1.0f, 3.0f, 0.0f}));
	CHECK(corner.contains({3.0f, 1.0f, 2.9f}));
	CHECK_FALSE(corner.contains({3.0f, 3.0f, 0.0f}));
	CHECK_FALSE(corner.contains({1.0f, 1.0f, 3.1f}));
	CHECK_FALSE(corner.contains({5.0f, 1.0f, 0.0f}));
}

TEST_CASE("a dialog has lines that follow each other")
{
	const auto make_items = [](const std::string& name, const std::vector<std::string>& texts)
	{
		std::vector<TestElement> items;
		for (const std::string& text : texts) items.push_back(make_text("item", text));
		return make_element(name, {}, items);
	};
	const auto make_line = [&](const Attributes& attributes, const std::vector<std::string>& links, const std::string& speaker, const std::string& text, const std::vector<std::string>& needed = {}, const std::vector<std::string>& links_back = {}) { return make_element("Shot", attributes, {make_items("Links", links), make_items("LinksBack", links_back), make_element("FlagChecks", {}, {make_items("true", needed), make_items("false", {"0;1"})}), make_element("FlagSets", {}, {make_items("true", {"0;0"})}), make_text("Speaker", speaker), make_text("Cue", text)}); };
	const TestElement dialog = make_element("dialog", {{"name", "Rose"}, {"automated", "0"}, {"rotatecharacters", "0"}}, {make_line({{"id", "1"}}, {"0.0"}, "Player", "Goodbye."), make_line({{"id", "0"}}, {"0.0"}, "Player", "Hello!"), make_line({{"id", "0.0"}, {"npc", "1"}, {"end", "1"}}, {}, "Rose", "Hm."), make_line({{"sortkey", "1"}}, {"1", "0"}, "Rose", "Who are you?"), make_line({{"sortkey", "0"}}, {"1", "0"}, "Rose", "You again.", {"Quest_Closed_Pigs"}, {"2"}), make_line({{"id", "2"}}, {"0.0"}, "Player", "[MindRead]"), make_element("Cast", {}, {make_element("Actor", {{"name", "Rose"}, {"actor", "BrokenValley_Rose"}})})});
	const TestElement broken = make_element("dialog", {}, {make_line({{"id", "0"}}, {"7"}, "Rose", "")});
	const TemporaryDirectory directory;
	const formats::GameFiles files({directory.write("a.dv2", make_archive({{episode_directory + "Dialogs\\Rose.xml", to_file(dialog)}, {episode_directory + "Dialogs\\Broken.xml", to_file(broken)}}))});
	const std::optional<world::Dialog> loaded = world::load_dialog(files, world::Episode::EgoDraconis, "rose");
	REQUIRE(loaded);
	CHECK_FALSE(loaded->is_automated);
	CHECK_FALSE(loaded->turns_characters);
	CHECK(loaded->cast.at("Rose") == "BrokenValley_Rose");
	REQUIRE(loaded->lines.size() == 6);
	// the special ones come first
	REQUIRE(loaded->beginnings.size() == 2);
	const world::Dialog::Line& first = loaded->lines[loaded->beginnings[0]];
	CHECK(first.text == "You again.");
	CHECK_FALSE(first.is_choice);
	CHECK(first.needed_flags == std::vector<std::string>{"Quest_Closed_Pigs"});
	CHECK(first.forbidden_flags == std::vector<std::string>{"0;1"});
	CHECK(first.set_flags == std::vector<std::string>{"0;0"});
	// also those that belong to another branch
	REQUIRE(first.next.size() == 3);
	CHECK(loaded->lines[first.next[2]].reads_mind);
	const world::Dialog::Line& choice = loaded->lines[first.next[0]];
	CHECK(choice.text == "Hello!");
	CHECK(choice.is_choice);
	CHECK_FALSE(choice.reads_mind);
	CHECK(loaded->lines[choice.next.at(0)].is_end);
	CHECK_FALSE(world::load_dialog(files, world::Episode::EgoDraconis, "Nobody"));
	CHECK_THROWS_AS(world::load_dialog(files, world::Episode::EgoDraconis, "Broken"), formats::FormatError);
}

TEST_CASE("quests have a text for each status")
{
	const TestElement status = make_element("Item", {}, {make_text("Status", "Completed2"), make_text("StatusType", "Completed"), make_text("ShortDescription", "Done."), make_text("LongDescription", "I did it."), make_element("RewardIDs", {}, {make_text("Reward", "Gold")})});
	const TestElement quests = make_element("root", {}, {make_element("Quests", {}, {make_element("QuestPrototypes", {}, {make_element("Quest", {{"name", "High and Dry"}, {"mainquest", "True"}}, {status})})})});
	const TemporaryDirectory directory;
	const formats::GameFiles files({directory.write("a.dv2", make_archive({{episode_directory + "rpgstats_questprototypes.xml", to_file(quests)}}))});
	const std::unordered_map<std::string, world::Quest> loaded = world::load_quests(files, world::Episode::EgoDraconis);
	REQUIRE(loaded.contains("high and dry"));
	const world::Quest& quest = loaded.at("high and dry");
	CHECK(quest.is_main);
	const world::Quest::Status* const completed = quest.find_status("completed2");
	REQUIRE(completed);
	CHECK(completed->kind == world::Quest::Kind::Completed);
	CHECK(completed->description == "I did it.");
	CHECK(completed->rewards == std::vector<std::string>{"Gold"});
	CHECK_FALSE(quest.find_status("Closed"));
}

TEST_CASE("paths are found by their names")
{
	const TestElement path = make_element("Path", {{"Name", "Patrol"}, {"Region", "Valley"}, {"SubRegion", "Main"}}, {make_element("WayPoint", {{"Name", "Gate"}}, {make_vector("1", "0", "0")}), make_element("WayPoint", {{"Name", "Tower"}}, {make_vector("2", "0", "0")})});
	const TemporaryDirectory directory;
	const formats::GameFiles files({directory.write("a.dv2", make_archive({{episode_directory + "Paths\\paths_v2.xml", to_file(make_element("root", {}, {make_element("CPathManager", {}, {path})}))}}))});
	const std::unordered_map<std::string, world::Path> paths = world::load_paths(files, world::Episode::EgoDraconis);
	REQUIRE(paths.size() == 1);
	CHECK(paths.at("patrol").level_directory == "World/Valley/Main");
	REQUIRE(paths.at("patrol").waypoints.size() == 2);
	CHECK(paths.at("patrol").waypoints[1].name == "Tower");
	CHECK(paths.at("patrol").waypoints[1].position.x == 2.0f);
}

TEST_CASE("groups think of others what their parents do")
{
	const auto make_rule = [](const std::string& first, const std::string& second, const std::string& value) { return make_element("Rule", {{"First", first}, {"Second", second}, {"Value", value}}); };
	const auto make_group = [](const std::string& name, const std::vector<std::string>& parents)
	{
		std::vector<TestElement> elements;
		for (const std::string& parent : parents) elements.push_back(make_element("Parent", {{"ParentName", parent}}));
		return make_element("Group", {{"GroupName", name}}, elements);
	};
	const TestElement alignments = make_element("root", {}, {make_element("Alignments", {}, {
		make_element("Rules", {}, {make_rule("Evil", "Player", "0"), make_rule("Evil", "Good", "0"), make_rule("Tame", "Player", "100"), make_rule("Champion", "Player", "50")}),
		make_element("Groups", {}, {make_group("Trolls", {"Evil"}), make_group("Tame", {"Trolls"}), make_group("Guards", {"Good"}), make_group("Champion ", {"Evil"}), make_group("Round", {"Round trip"}), make_group("Round trip", {"Round"})})
	})});
	const TemporaryDirectory directory;
	const formats::GameFiles files({directory.write("a.dv2", make_archive({{episode_directory + "rpgstats_alignments.xml", to_file(alignments)}}))});
	world::Factions factions = world::load_factions(files, world::Episode::EgoDraconis);
	CHECK(factions.get_attitude("trolls", "PLAYER") == world::Factions::hostile);
	CHECK(factions.get_attitude("Trolls", "Guards") == world::Factions::hostile);
	// nobody said anything about it in this direction
	CHECK(factions.get_attitude("Guards", "Trolls") == world::Factions::neutral);
	CHECK(factions.get_attitude("Tame", "Player") == world::Factions::friendly);
	CHECK(factions.get_attitude("Tame", "Trolls") == world::Factions::friendly);
	CHECK(factions.get_attitude("Champion ", "Player") == world::Factions::neutral);
	CHECK(factions.get_attitude("Round", "Player") == world::Factions::neutral);
	CHECK(factions.get_attitude("Round", "Round") == world::Factions::friendly);
	factions.set_attitude("Trolls", "Player", 100);
	CHECK(factions.get_attitude("Trolls", "Player") == world::Factions::friendly);
}

TEST_CASE("skills have levels with numbers in their texts")
{
	const auto make_level = [](const std::string& level, const std::string& first, const std::string& cost) { return make_element("Level", {{"Level", level}, {"Description", "Burns for [2] seconds and [1] damage"}, {"EnduranceCost", cost}, {"CooldownTime", "1.5"}, {"RequiredLevel", level}}, {make_element("Parameters", {{"Param1", first}, {"Param2", "3"}, {"Param3", " "}})}); };
	// from the highest one down; the fifth one can't be reached
	const TestElement skills = make_element("root", {}, {make_element("Skills", {}, {make_element("Skill", {{"UUID", "Fire Ball"}}, {make_level("5", "9", "9"), make_level("2", "7.25", "20"), make_level("1", "5", "14")}), make_element("Skill", {{"UUID", "Empty"}})})});
	const TestElement tree = make_element("root", {}, {make_element("SkillTree", {}, {make_element("Entry", {{"X", "2"}, {"Y", "3"}, {"SkillUUID", "fire ball"}}), make_element("Entry", {{"SkillUUID", "Nothing"}})})});
	const TestElement defaults = make_element("DefaultSkills", {}, {make_element("Skill", {{"UUID", "Fire Ball"}, {"Level", "7"}})});
	const TemporaryDirectory directory;
	const formats::GameFiles files({directory.write("a.dv2", make_archive({
		{episode_directory + "rpgstats_skillprototypes.xml", to_file(skills)},
		{episode_directory + "rpgstats_skilltree.xml", to_file(tree)},
		{episode_directory + "DefaultSkills.xml", to_file(defaults)}
	}))});
	const world::SkillData data = world::load_skill_data(files, world::Episode::EgoDraconis);
	CHECK(data.skills.size() == 1);
	const world::Skill* const skill = data.find("FIRE BALL");
	REQUIRE(skill);
	CHECK(skill->icon == "skillbutton_FireBall_normal");
	REQUIRE(skill->levels.size() == 2);
	CHECK(skill->levels[1].description == "Burns for 3 seconds and 7.25 damage");
	CHECK(skill->levels[1].cost == 20);
	CHECK(skill->levels[1].cooldown == 1.5f);
	CHECK(skill->levels[1].get(1) == 7.25f);
	CHECK(skill->levels[1].parameters.size() == 3);
	CHECK(skill->levels[1].get(3) == 0.0f);
	CHECK(skill->levels[1].get(4) == 0.0f);
	REQUIRE(skill->place);
	CHECK(skill->place->column == 2);
	CHECK(skill->first_level == 2);
	CHECK_FALSE(data.find("empty"));
}

TEST_CASE("the closest place of a river is at its bank or below whoever listens")
{
	const world::Area river{.level_directory = {}, .corners = {{0.0f, 0.0f}, {10.0f, 0.0f}, {10.0f, 2.0f}, {0.0f, 2.0f}}, .bottom = -1.0f, .top = 0.0f};
	const glm::vec3 beside = world::find_closest(river, {5.0f, 6.0f, 3.0f});
	CHECK(beside.x == Approx(5.0f));
	CHECK(beside.y == Approx(2.0f));
	CHECK(beside.z == Approx(0.0f));
	const glm::vec3 above = world::find_closest(river, {4.0f, 1.0f, 3.0f});
	CHECK(above.x == Approx(4.0f));
	CHECK(above.y == Approx(1.0f));
	const glm::vec3 behind_corner = world::find_closest(river, {-3.0f, -4.0f, 0.0f});
	CHECK(behind_corner.x == Approx(0.0f));
	CHECK(behind_corner.y == Approx(0.0f));
}

TEST_CASE("a level has its own sounds")
{
	const auto make_trigger = [&](const std::string& name, const std::string& region, const Attributes& attributes, const std::vector<TestElement>& contents)
	{
		std::vector<TestElement> all = contents;
		all.push_back(make_element("Trigger_base", {{"Region", region}, {"SubRegion", "Main"}, {"Active", "1"}}));
		return make_element("Trigger", {{"UUID", name}, {"Type", "4"}}, {make_element("Trigger", attributes, all)});
	};
	std::vector<TestElement> corners;
	for (const auto& [x, y] : {std::pair("0", "0"), std::pair("4", "0"), std::pair("4", "4")}) corners.push_back(make_element("AreaPoint", {}, {make_vector(x, y, "0")}));
	const TestElement area = make_element("Trigger_area", {}, {make_element("PolyArea", {{"Top", "3"}, {"Bottom", "-1"}}, {make_element("Points", {}, corners)})});
	const TestElement frog = make_element("Trigger_PointSound", {{"SoundEventName", "Frog"}}, {make_vector("7", "8", "9")});
	const TestElement music = make_element("Trigger_SoundArea", {}, {make_element("Soundbanks", {}, {make_element("Soundbank", {{"filename", "MU_Goblins"}})})});
	const TestElement triggers = make_element("root", {}, {make_element("CRpgStats_V2_TriggerManager", {}, {make_trigger("Frog1", "Valley", {}, {frog}), make_trigger("Frog2", "Elsewhere", {}, {frog}), make_trigger("Creek", "Valley", {{"SoundEvent", "River"}}, {area}), make_trigger("MusicArea_Camp", "Valley", {}, {music, area})})});
	const TestElement regions = make_element("root", {}, {make_element("Regions", {}, {make_element("Region", {{"RegionName", "Valley"}}, {make_element("SubRegion", {{"SubRegionName", "Main"}}, {make_element("Soundbanks", {}, {make_element("Soundbank", {{"FileName", "RS_Valley"}})})})})})});
	const TemporaryDirectory directory;
	const formats::GameFiles files({directory.write("a.dv2", make_archive({{episode_directory + "Triggers\\a.xml", to_file(triggers)}, {"soundbanks_win32_regions.xml", to_file(regions)}}))});
	const world::LevelSounds sounds = world::load_level_sounds(files, world::Episode::EgoDraconis, world::make_level_directory("Valley", "Main"));
	CHECK(sounds.event == "MusicRegion_Valley_Main");
	CHECK(sounds.banks == std::vector<std::string>{"rs_valley", "mu_goblins"});
	REQUIRE(sounds.points.size() == 1);
	CHECK(sounds.points[0].event == "Frog");
	CHECK(sounds.points[0].position.y == 8.0f);
	REQUIRE(sounds.noises.size() == 1);
	CHECK(sounds.noises[0].event == "River");
	REQUIRE(sounds.music.size() == 1);
	CHECK(sounds.music[0].name == "musicarea_camp");
	CHECK(sounds.music[0].area.contains({3.0f, 1.0f, 0.0f}));
}

TEST_CASE("a book has pages")
{
	const TestElement book = make_element("root", {}, {make_element("std_vector", {}, {make_element("Page", {}, {make_text("Text", "One.\\n\\nTwo.")}), make_element("Page", {}, {make_text("Text", "")}), make_element("Page", {}, {make_text("Text", "Three.")})})});
	const TemporaryDirectory directory;
	const formats::GameFiles files({directory.write("a.dv2", make_archive({{"Books\\English\\Win32\\Counting.xml", to_file(book)}}))});
	CHECK(world::load_book(files, "counting") == std::vector<std::string>{"One.\n\nTwo.", "Three."});
	CHECK(world::load_book(files, "Reading").empty());
}

TEST_CASE("effects have a model with its animations")
{
	const auto make_effect = [](const std::string& name, const std::string& file, const std::string& ends) { return make_element("effect", {{"Name", name}, {"KFMFileName", file}, {"AutoDestroy", ends}}); };
	const TestElement list = make_element("root", {}, {make_element("effectprototypes", {}, {make_effect("Spark", "Sparks\\Spark_A.kfm", "1"), make_effect("Glow", "Glow.kfm", "0"), make_effect("Lost", "Lost.kfm", "0")})});
	const TemporaryDirectory directory;
	const formats::GameFiles files({directory.write("a.dv2", make_archive({{"rpgstats_effectprototypes.xml", to_file(list)}, {"Win32\\Effects\\Sparks\\Spark_A.item", "x"}, {"Win32\\Effects\\Glow.item", "x"}}))});
	const world::EffectData data = world::load_effect_data(files);
	REQUIRE(data.find("SPARK"));
	CHECK(data.find("spark")->model_file == "win32/effects/sparks/spark_a.item");
	CHECK_FALSE(data.find("spark")->is_lasting);
	CHECK(data.find("Glow")->is_lasting);
	// it has no file
	CHECK_FALSE(data.find("Lost"));
}

TEST_CASE("traps do several things one after the other")
{
	using Kind = world::TrapStep::Kind;
	const world::Traps traps = world::parse_traps("//// the gate\r\n\r\ntrap 7\r\nbegin\r\n\tframe 1: unlockdoor My_Gate 0\r\n   frame 2: closedoor My_Gate 1.5   \r\nend\r\nframe 1: opendoor Lost 0\ntrap Fire_Auto\nbegin\n frame 1: shootprojectile 20.0 50.0 Point_1 2.0\n frame 1: applystatuseffect poisoned 5 450 0.0 // hurts\n frame 1: executeframe Fire_Auto 2 3\n frame 1: breaktrap 7 01\n frame 1: dance Point_1 0\n frame 1: opendoor My_Gate soon\n frame 1: shootprojectile 20.0\n");
	REQUIRE(traps.size() == 2);
	const world::Trap& gate = traps.at("7");
	REQUIRE(gate.size() == 2);
	CHECK(gate[0].kind == Kind::UnlockDoor);
	CHECK(gate[0].name == "my_gate");
	CHECK(gate[1].stage == 2);
	CHECK(gate[1].delay == Approx(1.5f));
	const world::Trap& fire = traps.at("fire_auto");
	REQUIRE(fire.size() == 4);
	CHECK(fire[0].kind == Kind::Shoot);
	CHECK(fire[0].name == "point_1");
	CHECK(fire[0].damage == Approx(20.0f));
	CHECK(fire[0].speed == Approx(50.0f));
	CHECK(fire[0].delay == Approx(2.0f));
	CHECK(fire[1].kind == Kind::Harm);
	CHECK(fire[1].seconds == Approx(5.0f));
	CHECK(fire[1].damage == Approx(450.0f));
	CHECK(fire[2].kind == Kind::Run);
	CHECK(fire[2].next_stage == 2);
	CHECK(fire[2].delay == Approx(3.0f));
	CHECK(fire[3].kind == Kind::Break);
	CHECK(world::parse_traps("").empty());
}
