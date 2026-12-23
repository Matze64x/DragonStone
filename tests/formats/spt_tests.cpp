#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "formats/byte_writer.hpp"
#include "formats/damage.hpp"
#include "formats/error.hpp"
#include "formats/spt.hpp"
#include "formats/spt_writer.hpp"

using Catch::Approx;

TEST_CASE("a tree has levels of branches, leaves and their place in an atlas")
{
	const formats::SptTree tree = formats::read_spt(make_spt_file());
	CHECK(tree.bark_texture == "Bark.tga");
	REQUIRE(tree.levels.size() == 3);
	CHECK(tree.levels[0].child_count == 6.0f);
	CHECK(tree.levels[0].length.get(0.5f) == Approx(0.8f));
	CHECK(tree.levels[1].segment_count == 4);
	REQUIRE(tree.leaves.size() == 1);
	CHECK(tree.leaves[0].texture == "Leaf.tga");
	CHECK(tree.leaves[0].size == std::array{0.1f, 0.2f});
	CHECK(tree.atlas == "Test_CompositeMap_Diffuse");
	REQUIRE(tree.atlas_leaves.size() == 1);
	// from above, while the file counts from below
	CHECK(tree.atlas_leaves[0].left == Approx(0.5f));
	CHECK(tree.atlas_leaves[0].right == Approx(0.75f));
	CHECK(tree.atlas_leaves[0].top == Approx(0.5f));
	CHECK(tree.atlas_leaves[0].bottom == Approx(0.75f));
}

TEST_CASE("a curve goes through its points")
{
	const formats::SptTree::Curve curve{.min = 10.0f, .max = 20.0f, .variance = 0.0f, .points = {{.x = 0.0f, .y = 0.0f, .direction_x = 1.0f, .direction_y = 1.0f, .reach = 0.1f}, {.x = 1.0f, .y = 1.0f, .direction_x = 1.0f, .direction_y = 1.0f, .reach = 0.1f}}};
	CHECK(curve.get(-1.0f) == Approx(10.0f));
	CHECK(curve.get(0.0f) == Approx(10.0f));
	CHECK(curve.get(0.5f) == Approx(15.0f).margin(0.01));
	CHECK(curve.get(1.0f) == Approx(20.0f));
	CHECK(curve.get(2.0f) == Approx(20.0f));
}

TEST_CASE("a damaged tree is read or rejected, but nothing else happens")
{
	CHECK_THROWS_AS(formats::read_spt(to_bytes("something else")), formats::FormatError);
	check_damaged(make_spt_file(), [](std::span<const std::byte> data) { formats::read_spt(data).levels[0].length.get(0.3f); });
}
