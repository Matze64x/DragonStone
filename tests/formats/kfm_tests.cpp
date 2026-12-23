#include <catch2/catch_test_macros.hpp>

#include "formats/byte_writer.hpp"
#include "formats/damage.hpp"
#include "formats/error.hpp"
#include "formats/kfm.hpp"

namespace
{
std::vector<std::byte> make_kfm()
{
	std::vector<std::byte> file = to_bytes(";Gamebryo KFM File Version 2.2.0.0b\n");
	append_u8(file, 1);
	append_string(file, ".\\Skeleton.nif");
	append_string(file, "Scene Root");
	for (int i = 0; i < 4; i++) append_u32(file, 0);
	append_u32(file, 2);
	append_u32(file, 7);
	append_string(file, ".\\Walk.kf");
	append_u32(file, 3);
	append_u32(file, 3);
	// two default transitions, then one with a pair of names and an animation in between
	append_u32(file, 8);
	append_u32(file, 5);
	append_u32(file, 8);
	append_u32(file, 4);
	append_u32(file, 8);
	append_u32(file, 2);
	append_f32(file, {0.25f});
	append_u32(file, 1);
	append_string(file, "start");
	append_string(file, "end");
	append_u32(file, 1);
	append_u32(file, 9);
	append_f32(file, {0.5f});
	append_u32(file, 8);
	append_string(file, ".\\Run.kf");
	append_u32(file, 0);
	append_u32(file, 0);
	append_u32(file, 0);
	return file;
}
} // namespace

TEST_CASE("a KFM file has a skeleton and animations")
{
	const formats::KfmFile file = formats::read_kfm(make_kfm());
	CHECK(file.skeleton_file == ".\\Skeleton.nif");
	REQUIRE(file.animations.size() == 2);
	CHECK(file.animations[0].id == 7);
	CHECK(file.animations[0].file == ".\\Walk.kf");
	CHECK(file.animations[0].index == 3);
	CHECK(file.animations[1].file == ".\\Run.kf");
}

TEST_CASE("a damaged KFM file is read or rejected, but nothing else happens")
{
	CHECK_THROWS_AS(formats::read_kfm(to_bytes("something else")), formats::FormatError);
	check_damaged(make_kfm(), [](std::span<const std::byte> data) { formats::read_kfm(data); });
}
