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
} // namespace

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
