#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "sim/navigation.hpp"
#include "sim/test_level.hpp"

namespace
{
using Catch::Approx;

float get_length(glm::vec3 start, const std::vector<glm::vec3>& path)
{
	float length = 0.0f;
	for (const glm::vec3& corner : path)
	{
		length += glm::distance(start, corner);
		start = corner;
	}
	return length;
}
} // namespace

TEST_CASE("a path goes straight if nothing is in the way")
{
	sim::Navigation navigation(TestLevel{});
	const std::vector<glm::vec3> path = navigation.find_path({-5.0f, -3.0f, 0.0f}, {6.0f, 4.0f, 0.0f});
	REQUIRE_FALSE(path.empty());
	CHECK(path.back().x == Approx(6.0f).margin(0.05));
	CHECK(path.back().y == Approx(4.0f).margin(0.05));
	CHECK(path.back().z == Approx(0.0f).margin(0.2));
	CHECK(get_length({-5.0f, -3.0f, 0.0f}, path) == Approx(glm::length(glm::vec2(11.0f, 7.0f))).margin(0.1));
}

TEST_CASE("a path goes around walls and through doors")
{
	TestLevel level;
	level.add_box({30.0f, 0.5f, 3.0f}, {0.0f, 0.0f, 0.0f});
	sim::Navigation closed(level);
	const std::vector<glm::vec3> around = closed.find_path({0.0f, -5.0f, 0.0f}, {0.0f, 5.0f, 0.0f});
	REQUIRE(around.size() > 1);
	CHECK(around.back().y == Approx(5.0f).margin(0.05));
	CHECK(get_length({0.0f, -5.0f, 0.0f}, around) > 30.0f);

	level.placements.back().is_door = true;
	sim::Navigation open(level);
	CHECK(get_length({0.0f, -5.0f, 0.0f}, open.find_path({0.0f, -5.0f, 0.0f}, {0.0f, 5.0f, 0.0f})) == Approx(10.0f).margin(0.1));
}

TEST_CASE("a path to a place that can't be reached ends close to it")
{
	TestLevel level;
	level.add_box({4.0f, 4.0f, 3.0f}, {10.0f, 0.0f, 0.0f});
	sim::Navigation navigation(level);
	// on top of the box
	const std::vector<glm::vec3> path = navigation.find_path({0.0f, 0.0f, 0.0f}, {10.0f, 0.0f, 3.0f});
	REQUIRE_FALSE(path.empty());
	CHECK(path.back().z == Approx(0.0f).margin(0.2));
	// next to one of its sides
	CHECK(glm::distance(glm::vec2(path.back()), glm::vec2(10.0f, 0.0f)) < 3.0f);
	CHECK(navigation.find_path({500.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}).empty());
}

TEST_CASE("the ground is only found where one can walk")
{
	TestLevel level;
	level.add_box({4.0f, 4.0f, 3.0f}, {10.0f, 0.0f, 0.0f});
	const sim::Navigation navigation(level);
	CHECK(navigation.find_ground({2.0f, 2.0f, 0.5f}, 1.0f).value_or(glm::vec3(100.0f)).z == Approx(0.0f).margin(0.2));
	CHECK_FALSE(navigation.find_ground({40.0f, 0.0f, 0.0f}, 1.0f));
	// high above it
	CHECK_FALSE(navigation.find_ground({0.0f, 0.0f, 10.0f}, 1.0f));
}

TEST_CASE("ways are prepared only around the places that matter")
{
	TestLevel level;
	level.meshes[0] = make_box({1000.0f, 1000.0f, 1.0f});
	const std::size_t everywhere = sim::Navigation(level).get_polygon_count();
	level.places = {{0.0f, 0.0f, 0.0f}};
	const sim::Navigation navigation(level);
	CHECK(navigation.get_polygon_count() < everywhere / 4);
	CHECK(navigation.find_ground({50.0f, 0.0f, 0.0f}, 1.0f));
	CHECK_FALSE(navigation.find_ground({400.0f, 0.0f, 0.0f}, 1.0f));
}

TEST_CASE("without any ground, there are no ways")
{
	sim::Navigation navigation(sim::Geometry{});
	CHECK(navigation.find_path({0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}).empty());
	CHECK_FALSE(navigation.find_ground({0.0f, 0.0f, 0.0f}, 1.0f));
}

TEST_CASE("the ways through a level are kept, unless the file is damaged")
{
	const std::filesystem::path directory = std::filesystem::temp_directory_path() / "dragonstone_navigation_tests";
	std::filesystem::remove_all(directory);
	TestLevel level;
	level.add_box({1.0f, 10.0f, 3.0f}, {5.0f, 0.0f, 0.0f});
	const auto geometry = std::make_shared<const sim::Geometry>(level);
	const auto find = [&] { return sim::Navigation(geometry, directory).find_path({0.0f, 0.0f, 0.0f}, {10.0f, 0.0f, 0.0f}); };
	const std::vector<glm::vec3> path = find();
	REQUIRE(path.size() > 1);
	const auto list_files = [&] { return std::vector<std::filesystem::directory_entry>(std::filesystem::directory_iterator(directory), std::filesystem::directory_iterator()); };
	REQUIRE(list_files().size() == 1);
	CHECK(find() == path);
	// another level has another file
	level.add_box({1.0f, 1.0f, 1.0f}, {-5.0f, 0.0f, 0.0f});
	CHECK(sim::Navigation(std::make_shared<const sim::Geometry>(level), directory).get_polygon_count() > 0);
	CHECK(list_files().size() == 2);
	for (const std::filesystem::directory_entry& file : list_files())
	{
		std::fstream contents(file.path(), std::ios::binary | std::ios::in | std::ios::out);
		contents.seekp(std::streamoff(file.file_size() / 2));
		contents.write("damaged", 7);
	}
	CHECK(find() == path);
	for (const std::filesystem::directory_entry& file : list_files()) std::filesystem::resize_file(file.path(), 20);
	CHECK(find() == path);
	std::filesystem::remove_all(directory);
}
