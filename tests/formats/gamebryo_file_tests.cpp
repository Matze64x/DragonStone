#include <catch2/catch_test_macros.hpp>

#include "formats/byte_writer.hpp"
#include "formats/damage.hpp"
#include "formats/error.hpp"
#include "formats/gamebryo_file.hpp"
#include "formats/gamebryo_writer.hpp"

namespace
{
const std::vector<std::byte> test_file = make_gamebryo_file({{"NiNode", to_bytes("first")}, {"NiTriShape", to_bytes("")}, {"NiNode", to_bytes("third block")}}, {"Scene Root", "", "Bip01"});
} // namespace

TEST_CASE("a Gamebryo file has blocks, strings and roots")
{
	const formats::GamebryoFile file = formats::read_gamebryo_file(test_file);
	REQUIRE(file.blocks.size() == 3);
	CHECK(file.blocks[0].type == "NiNode");
	CHECK(file.blocks[1].type == "NiTriShape");
	CHECK(file.blocks[2].type == "NiNode");
	CHECK(file.blocks[1].data.empty());
	CHECK(std::vector(file.blocks[2].data.begin(), file.blocks[2].data.end()) == to_bytes("third block"));
	CHECK(file.strings == std::vector<std::string_view>{"Scene Root", "", "Bip01"});
	CHECK(file.roots == std::vector<uint32_t>{0});
}

TEST_CASE("a Gamebryo file is recognized by its start")
{
	CHECK(formats::is_gamebryo_file(test_file));
	CHECK_FALSE(formats::is_gamebryo_file(to_bytes("Gamebryo File Format, Version 4.0.0.2\n")));
	CHECK_FALSE(formats::is_gamebryo_file({}));
	CHECK_THROWS_AS(formats::read_gamebryo_file(to_bytes("something else")), formats::FormatError);
}

TEST_CASE("data after the end of a Gamebryo file is rejected")
{
	std::vector<std::byte> file = test_file;
	file.push_back(std::byte(0));
	CHECK_THROWS_AS(formats::read_gamebryo_file(file), formats::FormatError);
}

TEST_CASE("a damaged Gamebryo file is read or rejected, but nothing else happens")
{
	check_damaged(test_file, [](std::span<const std::byte> data) { formats::read_gamebryo_file(data); });
}
