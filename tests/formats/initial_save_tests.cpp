#include <catch2/catch_test_macros.hpp>

#include <libdeflate.h>

#include "formats/byte_writer.hpp"
#include "formats/damage.hpp"
#include "formats/error.hpp"
#include "formats/initial_save.hpp"

namespace
{
using Bytes = std::vector<std::byte>;

void append_marker(Bytes& data, uint32_t index, std::string_view name, bool belongs_to_story)
{
	append_u32(data, index);
	append_u32(data, 0);
	append_string(data, name);
	append_string(data, "Valley");
	append_string(data, "Main");
	append_f32(data, {1.5f, -2.0f});
	for (const int flag : {belongs_to_story ? 1 : 0, 1, 1, belongs_to_story ? 0 : 1, 0}) append_u8(data, uint8_t(flag));
	append_string(data, "Entrance");
	append_string(data, "Old Cave");
	append_u32(data, 0xffffffff);
}

Bytes make_contents()
{
	Bytes data;
	append_text(data, "something else");
	append_text(data, "SaveLoadPreMisc - CGameLogic_MapMarker_Manager");
	append_u32(data, 0);
	append_u32(data, 2);
	append_marker(data, 0, "Cave", false);
	append_marker(data, 1, "Secret", true);
	append_text(data, "the next part");
	return data;
}

Bytes pack(const Bytes& contents)
{
	libdeflate_compressor* const compressor = libdeflate_alloc_compressor(6);
	Bytes packed(libdeflate_zlib_compress_bound(compressor, contents.size()));
	packed.resize(libdeflate_zlib_compress(compressor, contents.data(), contents.size(), packed.data(), packed.size()));
	libdeflate_free_compressor(compressor);
	Bytes file;
	append_text(file, "names and numbers");
	append_u32(file, packed.size());
	file.insert(file.end(), packed.begin(), packed.end());
	return file;
}
} // namespace

TEST_CASE("the markers of the map are in a packed saved game")
{
	const std::vector<formats::MapMarker> markers = formats::read_map_markers(formats::unpack_initial_save(pack(make_contents())));
	REQUIRE(markers.size() == 2);
	CHECK(markers[0].name == "Cave");
	CHECK(markers[0].region == "Valley");
	CHECK(markers[0].part == "Main");
	CHECK(markers[0].x == 1.5f);
	CHECK(markers[0].y == -2.0f);
	CHECK(markers[0].kind == "Entrance");
	CHECK(markers[0].title == "Old Cave");
	CHECK_FALSE(markers[0].belongs_to_story);
	CHECK(markers[0].is_known);
	CHECK(markers[1].belongs_to_story);
	CHECK_FALSE(markers[1].is_known);
}

TEST_CASE("a saved game is unpacked however large it becomes")
{
	const Bytes contents(100000, std::byte(7));
	CHECK(formats::unpack_initial_save(pack(contents)) == contents);
}

TEST_CASE("damaged markers are rejected")
{
	CHECK_THROWS_AS(formats::unpack_initial_save(Bytes(100)), formats::FormatError);
	CHECK_THROWS_AS(formats::read_map_markers(Bytes(100)), formats::FormatError);
	check_damaged(make_contents(), [](std::span<const std::byte> data) { formats::read_map_markers(data); });
	check_damaged(pack(make_contents()), [](std::span<const std::byte> data) { formats::unpack_initial_save(data); });
}
