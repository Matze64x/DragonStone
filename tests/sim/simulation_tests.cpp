#include <cmath>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include "sim/collision.hpp"
#include "sim/simulation.hpp"

namespace
{
using Catch::Approx;

// with its lower side at the origin
sim::SolidMesh make_box(glm::vec3 size)
{
	sim::SolidMesh box;
	for (int i = 0; i < 8; i++) box.vertices.push_back(glm::vec3((i & 1 ? 0.5f : -0.5f) * size.x, (i & 2 ? 0.5f : -0.5f) * size.y, i & 4 ? size.z : 0.0f));
	box.indices = {0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5};
	return box;
}

// a floor of 40 x 40 meters whose surface is at 0, with boxes on it
struct TestLevel
{
	std::vector<sim::SolidMesh> meshes{make_box({40.0f, 40.0f, 1.0f})};
	std::vector<sim::SolidPlacement> placements{{.mesh = 0, .transform = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, -1.0f))}};

	void add_box(glm::vec3 size, glm::vec3 position)
	{
		meshes.push_back(make_box(size));
		placements.push_back({.mesh = meshes.size() - 1, .transform = glm::translate(glm::mat4(1.0f), position)});
	}
};

void run(sim::Simulation& simulation, float seconds)
{
	for (int i = 0; i < int(std::lround(seconds * float(sim::ticks_per_second))); i++) simulation.tick();
}
} // namespace

TEST_CASE("rays and balls stop at what is solid")
{
	TestLevel level;
	level.add_box({2.0f, 2.0f, 2.0f}, {0.0f, 5.0f, 0.0f});
	const sim::Collision collision(level.meshes, level.placements);
	CHECK(collision.cast_ray({0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f}, 10.0f).value_or(-1.0f) == Approx(4.0f).margin(0.01));
	CHECK(collision.cast_sphere({0.0f, 0.0f, 1.0f}, 0.5f, {0.0f, 1.0f, 0.0f}, 10.0f).value_or(-1.0f) == Approx(3.5f).margin(0.03));
	CHECK_FALSE(collision.cast_ray({0.0f, 0.0f, 1.0f}, {0.0f, -1.0f, 0.0f}, 10.0f));
	CHECK_FALSE(collision.cast_ray({0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f}, 3.0f));
	CHECK(collision.get_lowest_height() == Approx(-1.0f).margin(0.1));
}

TEST_CASE("placements are scaled and turned")
{
	TestLevel level;
	level.meshes.push_back(make_box({1.0f, 4.0f, 1.0f}));
	// twice as large, a quarter turn around the third axis: now it is 8 meters long along the first one
	level.placements.push_back({.mesh = 1, .transform = glm::scale(glm::rotate(glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 5.0f, 0.0f)), glm::radians(90.0f), glm::vec3(0.0f, 0.0f, 1.0f)), glm::vec3(2.0f))});
	const sim::Collision collision(level.meshes, level.placements);
	CHECK(collision.cast_ray({3.9f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f}, 10.0f).value_or(-1.0f) == Approx(4.0f).margin(0.02));
	CHECK_FALSE(collision.cast_ray({4.1f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f}, 10.0f));
}

TEST_CASE("a player falls to the ground and runs")
{
	const TestLevel level;
	sim::Collision collision(level.meshes, level.placements);
	sim::Simulation simulation(collision);
	const std::size_t player = simulation.add_player({0.0f, 0.0f, 2.0f}, 0.0f);
	run(simulation, 1.0f);
	CHECK(simulation.get_player(player).is_on_ground);
	CHECK(simulation.get_player(player).position.z == Approx(0.0f).margin(0.05));
	simulation.set_input(player, {.direction = {1.0f, 0.0f}});
	run(simulation, 2.0f);
	const sim::PlayerState& state = simulation.get_player(player);
	CHECK(state.position.x > 11.0f);
	CHECK(state.position.x < 12.1f);
	CHECK(glm::length(glm::vec2(state.velocity)) == Approx(6.0f).margin(0.05));
	// it looks to where it goes
	CHECK(state.yaw == Approx(std::acos(0.0f)).margin(0.01));
	simulation.set_input(player, {});
	run(simulation, 0.5f);
	CHECK(glm::length(simulation.get_player(player).velocity) == Approx(0.0f).margin(0.01));
}

TEST_CASE("walls stop a player, low steps don't")
{
	TestLevel level;
	level.add_box({10.0f, 1.0f, 3.0f}, {0.0f, 5.0f, 0.0f});
	level.add_box({4.0f, 4.0f, 0.3f}, {0.0f, -5.0f, 0.0f});
	sim::Collision collision(level.meshes, level.placements);
	sim::Simulation simulation(collision);
	const std::size_t first = simulation.add_player({0.0f, 0.0f, 0.1f}, 0.0f);
	const std::size_t second = simulation.add_player({0.0f, 0.0f, 0.1f}, 0.0f);
	simulation.set_input(first, {.direction = {0.0f, 1.0f}});
	simulation.set_input(second, {.direction = {0.0f, -1.0f}});
	run(simulation, 1.0f);
	CHECK(simulation.get_player(first).position.y < 4.5f);
	CHECK(simulation.get_player(first).position.y > 3.9f);
	CHECK(simulation.get_player(first).velocity.y < 1.0f);
	CHECK(simulation.get_player(second).position.y < -4.5f);
	CHECK(simulation.get_player(second).position.z == Approx(0.3f).margin(0.06));
}

TEST_CASE("a jump goes over something low, and lands again")
{
	TestLevel level;
	level.add_box({10.0f, 0.4f, 1.0f}, {0.0f, 4.0f, 0.0f});
	sim::Collision collision(level.meshes, level.placements);
	sim::Simulation simulation(collision);
	const std::size_t player = simulation.add_player({0.0f, 0.0f, 0.0f}, 0.0f);
	simulation.set_input(player, {.direction = {0.0f, 1.0f}});
	run(simulation, 0.35f);
	simulation.set_input(player, {.direction = {0.0f, 1.0f}, .jumps = true});
	float height = 0.0f;
	for (int i = 0; i < 90; i++)
	{
		simulation.tick();
		height = std::max(height, simulation.get_player(player).position.z);
	}
	CHECK(height > 1.2f);
	CHECK(height < 1.7f);
	CHECK(simulation.get_player(player).position.y > 6.0f);
	CHECK(simulation.get_player(player).is_on_ground);
}

TEST_CASE("whoever falls out of the level comes back")
{
	const TestLevel level;
	sim::Collision collision(level.meshes, level.placements);
	sim::Simulation simulation(collision);
	const std::size_t player = simulation.add_player({19.0f, 0.0f, 0.0f}, 0.0f);
	run(simulation, 0.2f);
	simulation.set_input(player, {.direction = {1.0f, 0.0f}});
	run(simulation, 1.0f);
	CHECK(simulation.get_player(player).position.z < -1.0f);
	simulation.set_input(player, {});
	run(simulation, 5.0f);
	CHECK(simulation.get_player(player).position.z == Approx(0.0f).margin(0.1));
}

TEST_CASE("nonsense from another machine does no harm")
{
	const TestLevel level;
	sim::Collision collision(level.meshes, level.placements);
	sim::Simulation simulation(collision);
	const std::size_t player = simulation.add_player({0.0f, 0.0f, 0.0f}, 0.0f);
	simulation.set_input(player, {.direction = {std::nanf(""), INFINITY}});
	run(simulation, 0.5f);
	simulation.set_input(player, {.direction = {1000.0f, 0.0f}});
	run(simulation, 1.0f);
	CHECK(simulation.get_player(player).position.x < 6.5f);
	CHECK(std::isfinite(simulation.get_player(player).position.y));
}

TEST_CASE("the same inputs give the same game")
{
	TestLevel level;
	level.add_box({3.0f, 3.0f, 0.4f}, {2.0f, 2.0f, 0.0f});
	sim::Collision collision(level.meshes, level.placements);
	const auto play = [&]
	{
		sim::Simulation simulation(collision);
		const std::size_t player = simulation.add_player({0.0f, 0.0f, 0.0f}, 0.0f);
		for (int i = 0; i < 300; i++)
		{
			simulation.set_input(player, {.direction = {std::sin(float(i) * 0.05f), std::cos(float(i) * 0.03f)}, .jumps = i % 70 == 0});
			simulation.tick();
		}
		return simulation.get_player(player).position;
	};
	CHECK(play() == play());
}
