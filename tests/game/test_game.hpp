#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "formats/byte_writer.hpp"
#include "formats/nif_writer.hpp"
#include "formats/xml_writer.hpp"
#include "game/game.hpp"

// The files of a tiny game, for tests.

using Bytes = std::vector<std::byte>;

inline std::string to_text(const Bytes& data)
{
	return {reinterpret_cast<const char*>(data.data()), data.size()};
}

inline void append_hidden(Bytes& file, std::string_view text)
{
	for (const char c : text) append_u8(file, uint8_t(c) ^ 0xad);
	append_u8(file, 0xad);
}

inline void append_numbers(Bytes& file, std::initializer_list<std::size_t> numbers)
{
	for (const std::size_t number : numbers) append_u32(file, number);
}

inline void append_flags(Bytes& file, std::initializer_list<std::size_t> flags)
{
	for (const std::size_t flag : flags) append_u8(file, flag);
}

inline void append_function(Bytes& file, std::string_view name, uint8_t kind, uint32_t node, std::size_t parameter_count)
{
	append_numbers(file, {0, 0, 0, node});
	append_u8(file, kind);
	append_numbers(file, {0, 0, 0, 0});
	append_hidden(file, name);
	append_u32(file, 0);
	append_u8(file, parameter_count);
	for (std::size_t i = 0; i < parameter_count; i++) append_u32(file, 3);
}

// what the story does; the arguments are texts, or the name of the region if there is none
struct Action
{
	std::string_view name;
	std::vector<std::optional<std::string_view>> arguments;
};

// IF <event>(_, _v0, _) THEN <action>
inline void append_rule(Bytes& file, uint32_t number, const Action& action)
{
	append_u8(file, 7);
	append_numbers(file, {number, 0});
	append_hidden(file, "");
	append_numbers(file, {0, 0, 0, number - 1, 1, 0, 0, 0, 0});
	append_u8(file, 0);
	append_u32(file, 1);
	append_hidden(file, action.name);
	append_flags(file, {1, action.arguments.size()});
	const auto append_constant = [&](std::string_view text)
	{
		append_flags(file, {0, '0'});
		append_u32(file, 4);
		append_hidden(file, text);
		append_flags(file, {1, 0, 0});
	};
	for (const std::optional<std::string_view>& argument : action.arguments)
	{
		if (argument)
		{
			append_constant(*argument);
			continue;
		}
		append_flags(file, {1, '0'});
		append_u32(file, 0);
		append_flags(file, {0, 0, 0, 0, 0, 1});
	}
	append_u8(file, 0);
	append_u32(file, 0);
	// the variable
	append_flags(file, {1, 1, '0'});
	append_u32(file, 0);
	append_flags(file, {0, 0, 0, 0, 0, 1});
	append_u32(file, 0);
}

// tells when the players come and go, or does something else when they come
inline std::string make_story(const std::optional<Action>& arrival = std::nullopt)
{
	const auto make_message = [](std::string_view event) { return Action{.name = "EngineShowMessageBox", .arguments = {"ENGINE_Divinity", std::nullopt, "OK", "", event}}; };
	const std::array<Action, 2> actions{arrival.value_or(make_message("EngineRegionLoaded")), make_message("EngineRegionEnded")};
	Bytes file;
	append_u8(file, 0);
	append_text(file, "Osiris save file dd. Version 1.4.");
	append_flags(file, {0, 1, 4, 0, 0});
	file.resize(file.size() + 0x80);
	append_numbers(file, {0, 0});
	append_u32(file, arrival ? 4 : 3);
	append_function(file, "EngineRegionLoaded", 1, 1, 3);
	append_function(file, "EngineRegionEnded", 1, 3, 3);
	append_function(file, "EngineShowMessageBox", 3, 0, 5);
	if (arrival) append_function(file, arrival->name, 3, 0, arrival->arguments.size());
	append_u32(file, 4);
	uint32_t number = 1;
	for (const std::string_view event : {"EngineRegionLoaded", "EngineRegionEnded"})
	{
		append_u8(file, 2);
		append_numbers(file, {number, 0});
		append_hidden(file, event);
		append_u8(file, 3);
		append_numbers(file, {1, number + 1, 0, 1});
		append_rule(file, number + 1, actions[number / 2]);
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

inline std::string make_level_file()
{
	NifWriter writer;
	writer.add_node("Scene Root", {1});
	writer.add_mesh("Square", 2, nothing, {});
	writer.add_square_data();
	return to_text(writer.finish());
}

// goes on until nobody wants an answer anymore, and returns what was said
inline std::vector<std::string> read_messages(game::Game& game)
{
	std::vector<std::string> texts;
	while (game.get_message(0))
	{
		texts.push_back(game.get_message(0)->name + " " + game.get_message(0)->text);
		const game::PlayerInput input{.choice = 0};
		game.tick(std::span(&input, 1));
	}
	return texts;
}

using Attributes = std::vector<std::pair<std::string, std::string>>;

inline TestElement make_element(const std::string& name, const Attributes& attributes, const std::vector<TestElement>& children = {})
{
	return {.name = name, .attributes = attributes, .children = children, .text = {}};
}

inline std::string make_xml(const TestElement& contents)
{
	return to_text(make_xml_file(make_element("root", {}, {contents})));
}

// something in the valley, one meter from the middle for each number
inline TestElement make_item(const std::string& name, const std::string& prototype, int number)
{
	const auto make_vector = [](const std::string& x, const std::string& y, const std::string& z) { return make_element("NiPoint3", {{"x", x}, {"y", y}, {"z", z}}); };
	return make_element("Item", {{"UUID", name}, {"PrototypeUUID", prototype}, {"RegionName", "Valley"}, {"SubRegionName", "Main"}}, {make_element("NiMatrix3", {}, {make_vector("0", "0", "1"), make_vector("0", "1", "0"), make_vector("1", "0", "0")}), make_vector(std::to_string(number * 10), "0", "0")});
}
