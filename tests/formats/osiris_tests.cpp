#include <functional>
#include <initializer_list>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

#include "formats/byte_writer.hpp"
#include "formats/damage.hpp"
#include "formats/error.hpp"
#include "formats/osiris.hpp"

namespace
{
using formats::OsirisStory;
using Bytes = std::vector<std::byte>;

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

void append_integer(Bytes& file, uint32_t value)
{
	append_u8(file, '0');
	append_numbers(file, {1, value});
}

void append_name(Bytes& file, std::string_view name)
{
	append_u8(file, '0');
	append_u32(file, 8);
	append_hidden(file, name);
}

void append_function(Bytes& file, std::string_view name, uint8_t kind, uint32_t node, std::initializer_list<std::size_t> types, uint8_t answers)
{
	append_numbers(file, {10, 1, 1, node});
	append_u8(file, kind);
	append_numbers(file, {0, 0, 0, 0});
	append_hidden(file, name);
	append_u32(file, 1);
	append_u8(file, answers);
	append_u8(file, types.size());
	append_numbers(file, types);
}

// a parameter that is the first variable
void append_variable(Bytes& file)
{
	append_u8(file, 1);
	append_u8(file, '0');
	append_u32(file, 0);
	append_flags(file, {0, 0, 0, 0, 0, 1});
}

// IF Enter(_v0) AND NOT Visited(_v0) AND _v0 != 3 THEN Visited(_v0); Say("Hello", 1.5); GoalCompleted
Bytes make_story()
{
	Bytes file;
	append_u8(file, 0);
	append_text(file, "Osiris save file dd. 12/14/10. Version 1.4.");
	append_flags(file, {0, 1, 4, 0, 0});
	file.resize(file.size() + 0x80);
	append_u32(file, 0);
	// objects
	append_u32(file, 1);
	append_hidden(file, "CHARACTER_Rose");
	append_u8(file, 8);
	append_numbers(file, {1, 2, 3, 4});
	append_u32(file, 4);
	append_function(file, "Enter", 1, 1, {8}, 0);
	append_function(file, "Visited", 4, 2, {8}, 0);
	append_function(file, "Say", 3, 0, {3, 2}, 0);
	append_function(file, "GetGold", 2, 0, {8, 1}, 0x40);
	// nodes
	append_u32(file, 5);
	append_u8(file, 2);
	append_numbers(file, {1, 0});
	append_hidden(file, "Enter");
	append_u8(file, 1);
	append_numbers(file, {1, 3, 1, 1});
	append_u8(file, 1);
	append_numbers(file, {2, 1});
	append_hidden(file, "Visited");
	append_u8(file, 1);
	append_numbers(file, {1, 3, 2, 1});
	append_u8(file, 5);
	append_numbers(file, {3, 0});
	append_hidden(file, "");
	append_numbers(file, {4, 0, 1, 1, 2, 1, 2});
	for (int i = 0; i < 2; i++)
	{
		append_numbers(file, {0, 0, 0, 0});
		append_u8(file, 0);
	}
	append_u8(file, 6);
	append_numbers(file, {4, 0});
	append_hidden(file, "");
	append_numbers(file, {5, 0, 1, 3, 3, 0, 0, 0, 0});
	append_flags(file, {0, 0, 0xff});
	append_u8(file, '0');
	append_u32(file, 0);
	append_integer(file, 3);
	append_u32(file, 5);
	append_u8(file, 7);
	append_numbers(file, {5, 0});
	append_hidden(file, "");
	append_numbers(file, {0, 0, 0, 4, 3, 0, 0, 0, 0});
	append_u8(file, 0);
	append_u32(file, 3);
	append_hidden(file, "Visited");
	append_flags(file, {1, 1});
	append_variable(file);
	append_u8(file, 0);
	append_u32(file, 0);
	append_hidden(file, "Say");
	append_flags(file, {1, 2, 0});
	append_u8(file, '0');
	append_u32(file, 3);
	append_u8(file, 1);
	append_hidden(file, "Hello");
	append_flags(file, {1, 0, 0, 0});
	append_u8(file, '0');
	append_u32(file, 2);
	append_f32(file, {1.5f});
	append_flags(file, {1, 0, 0, 0});
	append_u32(file, 0);
	append_hidden(file, "");
	append_u32(file, 1);
	append_u8(file, 1);
	append_variable(file);
	append_u32(file, 12);
	// adapters: a variable; a constant and a variable; the variable again
	append_u32(file, 3);
	append_u32(file, 1);
	append_flags(file, {0, 1, 0, 1, 0, 0});
	append_u32(file, 2);
	append_flags(file, {1, 0});
	append_name(file, "CHARACTER_Rose");
	append_flags(file, {2, 0xff, 0, 1, 0, 1});
	append_u32(file, 3);
	append_flags(file, {0, 1, 0, 1, 0, 0});
	// databases
	append_u32(file, 1);
	append_u32(file, 1);
	append_u8(file, 1);
	append_numbers(file, {8, 1});
	append_u8(file, 1);
	append_name(file, "CHARACTER_Rose");
	// goals
	append_u32(file, 1);
	append_u32(file, 1);
	append_hidden(file, "Village");
	append_u8(file, 0);
	append_numbers(file, {0, 0});
	append_u8(file, 0);
	append_u32(file, 1);
	append_hidden(file, "Visited");
	append_flags(file, {1, 1, 0});
	append_name(file, "CHARACTER_Sue");
	append_flags(file, {1, 0, 0, 1});
	append_u32(file, 0);
	append_u32(file, 0);
	append_u32(file, 0);
	return file;
}
} // namespace

TEST_CASE("a story has functions, rules and goals")
{
	const OsirisStory story = formats::read_osiris(make_story());
	REQUIRE(story.functions.size() == 4);
	CHECK(story.functions[0].name == "Enter");
	CHECK(story.functions[1].kind == OsirisStory::FunctionKind::Database);
	CHECK(story.functions[3].is_answer == std::vector<bool>{false, true});
	REQUIRE(story.nodes.size() == 6);
	const OsirisStory::Join& join = std::get<OsirisStory::Join>(story.nodes[3]);
	CHECK(join.is_negated);
	CHECK(join.left == 1);
	CHECK(join.right_adapter == 2);
	const OsirisStory::Compare& compare = std::get<OsirisStory::Compare>(story.nodes[4]);
	CHECK(compare.comparison == OsirisStory::Comparison::NotEqual);
	CHECK(compare.left.variable == 0u);
	CHECK(compare.right.value == OsirisStory::Value(int32_t(3)));
	const OsirisStory::Rule& rule = std::get<OsirisStory::Rule>(story.nodes[5]);
	REQUIRE(rule.calls.size() == 3);
	CHECK(rule.calls[0].parameters.at(0).variable == 0u);
	CHECK(rule.calls[1].parameters.at(0).value == OsirisStory::Value(std::string("Hello")));
	CHECK(rule.calls[1].parameters.at(1).value == OsirisStory::Value(1.5f));
	CHECK(rule.calls[2].name.empty());
	CHECK(rule.calls[2].goal == 1);
	CHECK(rule.variables.size() == 1);
	REQUIRE(story.adapters.size() == 4);
	CHECK(story.adapters[2].columns.at(0).constant == OsirisStory::Value(std::string("CHARACTER_Rose")));
	CHECK(story.adapters[2].columns.at(1).variable == 0u);
	REQUIRE(story.goals.size() == 2);
	CHECK(story.goals[1].name == "Village");
	REQUIRE(story.goals[1].init_calls.size() == 1);
	CHECK(story.goals[1].init_calls[0].is_removal);
}

TEST_CASE("a damaged story is read or rejected, but nothing else happens")
{
	CHECK_THROWS_AS(formats::read_osiris(to_bytes("something else")), formats::FormatError);
	check_damaged(make_story(), [](std::span<const std::byte> data) { formats::read_osiris(data); });
}
