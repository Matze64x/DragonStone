#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "world/maps.hpp"

using Catch::Approx;

TEST_CASE("two places tell where all others are on a map")
{
	// 100 pixels are 100 meters, and north is above
	const std::optional<world::Map> map = world::make_map("Valley", 1000.0f, {{500.0f, 500.0f}, {600.0f, 400.0f}}, {{0.0f, 0.0f}, {100.0f, 100.0f}});
	REQUIRE(map);
	const glm::vec2 east = map->find_place({200.0f, 0.0f});
	CHECK(east.x == Approx(0.7f));
	CHECK(east.y == Approx(0.5f));
	const glm::vec2 north = map->find_place({0.0f, 200.0f});
	CHECK(north.x == Approx(0.5f));
	CHECK(north.y == Approx(0.3f));
	CHECK(map->get_part_name(2, 7) == "Valley_C_7");
}

TEST_CASE("a map can be turned")
{
	// north is on the right
	const std::optional<world::Map> map = world::make_map("Valley", 100.0f, {{50.0f, 50.0f}, {60.0f, 50.0f}}, {{10.0f, 10.0f}, {10.0f, 30.0f}});
	REQUIRE(map);
	const glm::vec2 north = map->find_place({10.0f, 50.0f});
	CHECK(north.x == Approx(0.7f));
	CHECK(north.y == Approx(0.5f));
	// so east is below
	const glm::vec2 east = map->find_place({30.0f, 10.0f});
	CHECK(east.x == Approx(0.5f));
	CHECK(east.y == Approx(0.6f));
}

TEST_CASE("a map needs two different places")
{
	CHECK_FALSE(world::make_map("Valley", 100.0f, {{50.0f, 50.0f}, {60.0f, 50.0f}}, {{10.0f, 10.0f}, {10.0f, 10.0f}}));
	CHECK_FALSE(world::make_map("Valley", 0.0f, {{50.0f, 50.0f}, {60.0f, 50.0f}}, {{10.0f, 10.0f}, {20.0f, 10.0f}}));
	CHECK_FALSE(world::make_map("", 100.0f, {{50.0f, 50.0f}, {60.0f, 50.0f}}, {{10.0f, 10.0f}, {20.0f, 10.0f}}));
}
