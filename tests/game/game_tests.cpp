#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "formats/archive_writer.hpp"
#include "formats/byte_writer.hpp"
#include "formats/game_files.hpp"
#include "formats/nif_writer.hpp"
#include "formats/xml_writer.hpp"
#include "game/game.hpp"
#include "model/texture_cache.hpp"
#include "world/level.hpp"

namespace
{
using Bytes = std::vector<std::byte>;

std::string to_text(const Bytes& data)
{
	return {reinterpret_cast<const char*>(data.data()), data.size()};
}

void append_hidden(Bytes& file, std::string_view text)
{
	for (const char c : text) append_u8(file, uint8_t(c) ^ 0xad);
	append_u8(file, 0xad);
}

void append_numbers(Bytes& file, std::initializer_list<std::size_t> numbers)
{
	for (const std::size_t number : numbers) append_u32(file, number);
}

void append_flags(Bytes& file, std::initializer_list<std::size_t> flags)
{
	for (const std::size_t flag : flags) append_u8(file, flag);
}

void append_function(Bytes& file, std::string_view name, uint8_t kind, uint32_t node, std::size_t parameter_count)
{
	append_numbers(file, {0, 0, 0, node});
	append_u8(file, kind);
	append_numbers(file, {0, 0, 0, 0});
	append_hidden(file, name);
	append_u32(file, 0);
	append_u8(file, parameter_count);
	for (std::size_t i = 0; i < parameter_count; i++) append_u32(file, 3);
}

// IF <event>(_, _v0, _) THEN EngineShowMessageBox(ENGINE_Divinity, _v0, "OK", "", <event>)
void append_rule(Bytes& file, uint32_t number, std::string_view event)
{
	append_u8(file, 7);
	append_numbers(file, {number, 0});
	append_hidden(file, "");
	append_numbers(file, {0, 0, 0, number - 1, 1, 0, 0, 0, 0});
	append_u8(file, 0);
	append_u32(file, 1);
	append_hidden(file, "EngineShowMessageBox");
	append_flags(file, {1, 5});
	const auto append_constant = [&](std::string_view text)
	{
		append_flags(file, {0, '0'});
		append_u32(file, 4);
		append_hidden(file, text);
		append_flags(file, {1, 0, 0});
	};
	append_constant("ENGINE_Divinity");
	append_flags(file, {1, '0'});
	append_u32(file, 0);
	append_flags(file, {0, 0, 0, 0, 0, 1});
	append_constant("OK");
	append_constant("");
	append_constant(event);
	append_u8(file, 0);
	append_u32(file, 0);
	// the variable
	append_flags(file, {1, 1, '0'});
	append_u32(file, 0);
	append_flags(file, {0, 0, 0, 0, 0, 1});
	append_u32(file, 0);
}

// tells when the players come and go
std::string make_story()
{
	Bytes file;
	append_u8(file, 0);
	append_text(file, "Osiris save file dd. Version 1.4.");
	append_flags(file, {0, 1, 4, 0, 0});
	file.resize(file.size() + 0x80);
	append_numbers(file, {0, 0});
	append_u32(file, 3);
	append_function(file, "EngineRegionLoaded", 1, 1, 3);
	append_function(file, "EngineRegionEnded", 1, 3, 3);
	append_function(file, "EngineShowMessageBox", 3, 0, 5);
	append_u32(file, 4);
	uint32_t number = 1;
	for (const std::string_view event : {"EngineRegionLoaded", "EngineRegionEnded"})
	{
		append_u8(file, 2);
		append_numbers(file, {number, 0});
		append_hidden(file, event);
		append_u8(file, 3);
		append_numbers(file, {1, number + 1, 0, 1});
		append_rule(file, number + 1, event);
		number += 2;
	}
	// one adapter: the second column is the variable
	append_numbers(file, {1, 1});
	append_flags(file, {0, 3, 0xff, 0, 0xff, 1, 0, 1});
	// no databases, one goal
	append_numbers(file, {0, 1, 1});
	append_hidden(file, "Travels");
	append_u8(file, 0);
	append_numbers(file, {0, 0});
	append_u8(file, 0);
	append_numbers(file, {0, 0, 0});
	return to_text(file);
}

std::string make_level_file()
{
	NifWriter writer;
	writer.add_node("Scene Root", {1});
	writer.add_mesh("Square", 2, nothing, {});
	writer.add_square_data();
	return to_text(writer.finish());
}

// goes on until nobody wants an answer anymore, and returns what was said
std::vector<std::string> read_messages(game::Game& game)
{
	std::vector<std::string> texts;
	while (game.get_message())
	{
		texts.push_back(game.get_message()->name + " " + game.get_message()->text);
		const game::PlayerInput input{.choice = 0};
		game.tick(std::span(&input, 1));
	}
	return texts;
}

using Attributes = std::vector<std::pair<std::string, std::string>>;

TestElement make_element(const std::string& name, const Attributes& attributes, const std::vector<TestElement>& children = {})
{
	return {.name = name, .attributes = attributes, .children = children, .text = {}};
}

std::string make_xml(const TestElement& contents)
{
	return to_text(make_xml_file(make_element("root", {}, {contents})));
}

// something in the valley, one meter from the middle for each number
TestElement make_item(const std::string& name, const std::string& prototype, int number)
{
	const auto make_vector = [](const std::string& x, const std::string& y, const std::string& z) { return make_element("NiPoint3", {{"x", x}, {"y", y}, {"z", z}}); };
	return make_element("Item", {{"UUID", name}, {"PrototypeUUID", prototype}, {"RegionName", "Valley"}, {"SubRegionName", "Main"}}, {make_element("NiMatrix3", {}, {make_vector("0", "0", "1"), make_vector("0", "1", "0"), make_vector("1", "0", "0")}), make_vector(std::to_string(number * 10), "0", "0")});
}
} // namespace

TEST_CASE("players take things, open containers and put on clothes")
{
	const std::string episode = "Episodes\\Episode_1_Extended\\";
	const TestElement prototypes = make_element("Items", {}, {
		make_element("item", {{"UUID", "Apple"}, {"ItemType", "Consumable"}, {"CanPickUp", "1"}, {"CanInteract", "1"}}),
		make_element("item", {{"UUID", "Coat"}, {"ItemType", "Armor"}, {"CanPickUp", "1"}, {"VisualUUID", "CoatVisual"}}, {make_element("preferredslots", {}, {make_element("preferredslot", {{"PreferredSlot", "torso"}})})}),
		make_element("item", {{"UUID", "IT_Gold"}, {"ItemType", "Gold"}}),
		make_element("item", {{"UUID", "Chest"}, {"ItemType", "Container"}, {"CanInteract", "1"}, {"InventoryPrototype", "ChestContents"}})
	});
	const auto make_slot = [](const std::string& item, const std::string& amount, const std::string& is_worn) { return make_element("prototypeslots", {}, {make_element("prototypeslot", {{"ItemUUID", item}, {"A", amount}, {"E", is_worn}})}); };
	const TemporaryDirectory directory;
	const formats::GameFiles files({directory.write("a.dv2", make_archive({
		{episode + "story\\story.div.osi", make_story()},
		{episode + "rpgstats_itemprototypes.xml", make_xml(prototypes)},
		{episode + "rpgstats_itemvisualprototypes.xml", make_xml(make_element("visuals", {}, {make_element("itemvisual", {{"UUID", "CoatVisual"}, {"ModelManagerName", "M_Torso_Coat"}, {"Folder", ""}, {"NifFileName", ""}})}))},
		{episode + "rpgstats_inventoryprototypes.xml", make_xml(make_element("inventoryprototypes", {}, {make_element("inventory", {{"UUID", "ChestContents"}}, {make_slot("Coat", "1", "0"), make_slot("IT_Gold", "30", "0")}), make_element("inventory", {{"UUID", "Player"}}, {make_slot("Coat", "1", "1")})}))},
		{episode + "Items\\a.xml", make_xml(make_element("CRpgStats_V2_ItemManager", {}, {make_item("GoldenApple", "Apple", 1)}))},
		{episode + "Regions\\Valley\\Items\\a.xml", make_xml(make_element("CRpgStats_V2_ItemManager", {}, {make_item("Apple_01", "Apple", 2), make_item("Chest_01", "Chest", 3)}))},
		{"Scripts\\CoreLibrary.lua", "--"},
		{"World\\Valley\\Main\\StaticMeshes.nif", make_level_file()}
	}))});
	model::TextureCache textures(files);
	game::Game game(files, {});
	game.start(game::LevelRequest{.level_directory = "World/Valley/Main"});
	const world::Level level = world::load_level(files, {}, world::Episode::EgoDraconis, "World/Valley/Main", textures);
	game.enter(level);
	read_messages(game);
	using Kind = game::PlayerInput::Command::Kind;
	const auto tick = [&](const game::PlayerInput& input) { game.tick(std::span(&input, 1)); };
	const auto use = [&](int number)
	{
		game.get_simulation()->move_player(0, {float(number * 10), 0.0f, 0.0f}, 0.0f);
		tick({.interacts = true});
	};
	const rpg::Hero& hero = game.get_hero(0);
	CHECK(game.get_outfit(0) == model::Outfit{{"torso", "Torso_Coat"}});

	use(1);
	use(2);
	CHECK(hero.inventory.count("apple") == 2);
	REQUIRE(level.items.size() == 3);
	CHECK_FALSE(game.is_item_visible(level.items[0]));
	CHECK_FALSE(game.is_item_visible(level.items[1]));
	// there is nothing left
	use(2);
	CHECK(hero.inventory.count("apple") == 2);

	use(3);
	REQUIRE(game.get_open_container());
	CHECK(game.get_open_container()->size() == 2);
	tick({.command = game::PlayerInput::Command{.kind = Kind::Take, .number = 100}});
	tick({.command = game::PlayerInput::Command{.kind = Kind::TakeAll}});
	CHECK_FALSE(game.get_open_container());
	CHECK(hero.gold == 30);
	CHECK(hero.inventory.count("coat") == 2);
	CHECK(game.get_notice() == "+ apple\n+ apple\n+ coat\n+ 30 it_gold");
	// one doesn't look into it again
	use(3);
	CHECK_FALSE(game.find_target(0));

	const uint64_t version = game.get_outfit_version();
	tick({.command = game::PlayerInput::Command{.kind = Kind::TakeOff, .slot = "torso"}});
	CHECK(game.get_outfit_version() != version);
	CHECK(game.get_outfit(0).empty());
	// without points, nothing happens
	tick({.command = game::PlayerInput::Command{.kind = Kind::RaiseStat, .number = 1}});
	CHECK(hero.stats.strength == 1);
}

TEST_CASE("the story knows when the players come into a level and leave it")
{
	const TemporaryDirectory directory;
	const formats::GameFiles files({directory.write("a.dv2", make_archive({
		{"Episodes\\Episode_1_Extended\\story\\story.div.osi", make_story()},
		{"Scripts\\CoreLibrary.lua", "--"},
		{"World\\Valley\\Main\\StaticMeshes.nif", make_level_file()},
		{"World\\City\\Main\\StaticMeshes.nif", make_level_file()}
	}))});
	model::TextureCache textures(files);
	game::Game game(files, {});
	game.start(game::LevelRequest{.level_directory = "World/Valley/Main"});
	REQUIRE(game.get_level_request());
	// the same object for all levels, like in the real game
	world::Level level = world::load_level(files, {}, world::Episode::EgoDraconis, "World/Valley/Main", textures);
	game.enter(level);
	CHECK_FALSE(game.get_level_request());
	CHECK(read_messages(game) == std::vector<std::string>{"EngineRegionLoaded Valley"});

	game.request_level({.level_directory = "World/City/Main"});
	level = world::load_level(files, {}, world::Episode::EgoDraconis, "World/City/Main", textures);
	game.enter(level);
	CHECK(read_messages(game) == std::vector<std::string>{"EngineRegionEnded Valley", "EngineRegionLoaded City"});

	// it is still the same one
	game.request_level({.level_directory = "World/City/Main"});
	game.enter(level);
	CHECK(read_messages(game).empty());
	CHECK(game.take_problems().empty());
}
