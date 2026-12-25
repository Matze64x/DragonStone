#include <algorithm>
#include <cmath>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "sim/collision.hpp"
#include "sim/simulation.hpp"
#include "sim/test_level.hpp"

namespace
{
using Catch::Approx;

void run(sim::Simulation& simulation, float seconds)
{
	for (int i = 0; i < int(std::lround(seconds * float(sim::ticks_per_second))); i++) simulation.tick();
}
} // namespace

TEST_CASE("rays and balls stop at what is solid")
{
	TestLevel level;
	level.add_box({2.0f, 2.0f, 2.0f}, {0.0f, 5.0f, 0.0f});
	const sim::Collision collision(level);
	CHECK(collision.cast_ray({0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f}, 10.0f).value_or(-1.0f) == Approx(4.0f).margin(0.01));
	CHECK(collision.cast_sphere({0.0f, 0.0f, 1.0f}, 0.5f, {0.0f, 1.0f, 0.0f}, 10.0f).value_or(-1.0f) == Approx(3.5f).margin(0.03));
	CHECK_FALSE(collision.cast_ray({0.0f, 0.0f, 1.0f}, {0.0f, -1.0f, 0.0f}, 10.0f));
	CHECK_FALSE(collision.cast_ray({0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f}, 3.0f));
	CHECK(collision.get_lowest_height() == Approx(-1.0f).margin(0.1));
}

TEST_CASE("solid things can be taken away and come back")
{
	TestLevel level;
	level.add_box({2.0f, 2.0f, 2.0f}, {0.0f, 5.0f, 0.0f});
	level.placements.back().name = "scenery/ledge";
	sim::Collision collision(level);
	const auto is_blocked = [&] { return collision.cast_ray({0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f}, 10.0f).has_value(); };
	CHECK(is_blocked());
	collision.set_solid("scenery/ledge", false);
	collision.set_solid("scenery/ledge", false);
	collision.set_solid("scenery/other", false);
	CHECK_FALSE(is_blocked());
	collision.set_solid("scenery/ledge", true);
	CHECK(is_blocked());
	collision.set_solid("scenery/ledge", false);
}

TEST_CASE("placements are scaled and turned")
{
	TestLevel level;
	level.meshes.push_back(make_box({1.0f, 4.0f, 1.0f}));
	// twice as large, a quarter turn around the third axis: now it is 8 meters long along the first one
	level.placements.push_back({.mesh = 1, .transform = glm::scale(glm::rotate(glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 5.0f, 0.0f)), glm::radians(90.0f), glm::vec3(0.0f, 0.0f, 1.0f)), glm::vec3(2.0f))});
	const sim::Collision collision(level);
	CHECK(collision.cast_ray({3.9f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f}, 10.0f).value_or(-1.0f) == Approx(4.0f).margin(0.02));
	CHECK_FALSE(collision.cast_ray({4.1f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f}, 10.0f));
}

TEST_CASE("a player falls to the ground and runs")
{
	const TestLevel level;
	sim::Collision collision(level);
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

TEST_CASE("slopes are as fast as flat ground, or can't be walked on")
{
	const auto measure = [](float degrees)
	{
		TestLevel level;
		// it begins at the player's feet and goes up
		level.meshes.push_back(make_box({10.0f, 60.0f, 1.0f}));
		level.placements.push_back({.mesh = level.meshes.size() - 1, .transform = glm::translate(glm::rotate(glm::mat4(1.0f), glm::radians(degrees), glm::vec3(1.0f, 0.0f, 0.0f)), glm::vec3(0.0f, 0.0f, -1.0f))});
		sim::Collision collision(level);
		sim::Simulation simulation(collision);
		const std::size_t player = simulation.add_player({0.0f, -4.0f, 0.1f}, 0.0f);
		simulation.set_input(player, {.direction = {0.0f, 1.0f}});
		run(simulation, 1.5f);
		const glm::vec3 start = simulation.get_player(player).position;
		run(simulation, 1.0f);
		return simulation.get_player(player).position - start;
	};
	const float flat = measure(0.0f).y;
	CHECK(flat > 5.0f);
	for (const float degrees : {10.0f, 25.0f, 40.0f, 47.0f})
	{
		INFO(degrees);
		const glm::vec3 way = measure(degrees);
		CHECK(way.y == Approx(flat).epsilon(0.03));
		CHECK(way.z == Approx(flat * std::tan(glm::radians(degrees))).epsilon(0.05));
	}
	CHECK(measure(60.0f).z < 0.3f);
}

TEST_CASE("walls stop a player, low steps don't")
{
	TestLevel level;
	level.add_box({10.0f, 1.0f, 3.0f}, {0.0f, 5.0f, 0.0f});
	level.add_box({4.0f, 4.0f, 0.3f}, {0.0f, -5.0f, 0.0f});
	sim::Collision collision(level);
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
	sim::Collision collision(level);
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
	CHECK(height > 2.0f);
	CHECK(height < 2.4f);
	CHECK(simulation.get_player(player).position.y > 6.0f);
	CHECK(simulation.get_player(player).is_on_ground);
}

TEST_CASE("Dragon Knights jump higher and further")
{
	const TestLevel level;
	sim::Collision collision(level);
	sim::Simulation simulation(collision);
	const std::size_t player = simulation.add_player({0.0f, -15.0f, 0.0f}, 0.0f);
	simulation.set_high_jumps(player, true);
	run(simulation, 0.1f);
	simulation.set_input(player, {.direction = {0.0f, 1.0f}, .jumps = true});
	float height = 0.0f;
	for (int i = 0; i < 100 && (i < 5 || !simulation.get_player(player).is_on_ground); i++)
	{
		simulation.tick();
		height = std::max(height, simulation.get_player(player).position.z);
	}
	CHECK(height > 4.2f);
	CHECK(height < 4.8f);
	CHECK(simulation.get_player(player).is_on_ground);
	CHECK(simulation.get_player(player).position.y == Approx(-15.0f + 10.7f).margin(0.5));
}

TEST_CASE("whoever falls out of the level comes back")
{
	const TestLevel level;
	sim::Collision collision(level);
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
	sim::Collision collision(level);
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
	sim::Collision collision(level);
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

namespace
{
// a level with one enemy 1.5 meters in front of the player
struct Duel
{
	TestLevel level;
	sim::Collision collision{level};
	sim::Navigation navigation{level};
	sim::Simulation simulation{collision};

	Duel()
	{
		world::Character goblin{.name = "Goblin", .faction = "Evil", .position = {0.0f, 1.5f, 0.0f}};
		goblin.combat = {.level = 1, .vitality = 10.0f};
		sim::Characters::Setup setup{.characters = {goblin}, .read_script = [](const std::string&) { return std::optional<std::string>(""); }};
		setup.factions.set_attitude("Evil", "Player", world::Factions::hostile);
		simulation.set_characters(std::make_unique<sim::Characters>(collision, navigation, std::move(setup)));
		simulation.add_player({0.0f, 0.0f, 0.0f}, 0.0f);
		simulation.get_characters()->set_player_fighter(0, {.melee_damage = {.min = 10, .max = 10}, .ranged_damage = {.min = 5, .max = 5}});
		run(30);
	}

	void run(int ticks)
	{
		for (int i = 0; i < ticks; i++) simulation.tick();
	}

	float get_health() { return simulation.get_characters()->get_state(0).health; }
};
} // namespace

TEST_CASE("a player's blows hit at their time and follow each other")
{
	Duel duel;
	duel.simulation.set_weapon(0, {.name = "1h", .animation_times = std::make_shared<const sim::AnimationTimes>(sim::AnimationTimes{{"melee_01_01_1h", {.seconds = 0.5f, .blows = {0.25f}}}, {"melee_01_02_1h", {.seconds = 0.5f, .blows = {0.1f, 0.3f}}}}), .reach = 1.3f});
	const float health = duel.get_health();
	duel.simulation.set_input(0, {.attacks = true});
	duel.run(10);
	CHECK(duel.simulation.get_player(0).animation == "melee_01_01_1h");
	CHECK(duel.simulation.is_fighting(0));
	CHECK(duel.get_health() == health);
	duel.run(10);
	CHECK(duel.get_health() == health - 10.0f);
	duel.run(15);
	CHECK(duel.simulation.get_player(0).animation == "melee_01_02_1h");
	duel.simulation.set_input(0, {});
	duel.run(30);
	// both hits of the second one count half
	CHECK(duel.get_health() == health - 20.0f);
	CHECK(duel.simulation.get_player(0).animation.empty());
	duel.run(60 * 7);
	CHECK_FALSE(duel.simulation.is_fighting(0));
	CHECK(duel.get_health() == health - 20.0f);
}

TEST_CASE("a player's arrows hit who is aimed at")
{
	Duel duel;
	duel.simulation.set_weapon(0, {.name = "bow", .shoots = true});
	const float health = duel.get_health();
	duel.simulation.set_input(0, {.attacks = true, .aim = {1.0f, 0.0f, 0.0f}});
	duel.run(30);
	duel.simulation.set_input(0, {});
	duel.run(60);
	CHECK(duel.get_health() == health);
	duel.simulation.set_input(0, {.attacks = true, .aim = {0.0f, 1.0f, 0.0f}});
	duel.run(30);
	duel.simulation.set_input(0, {});
	duel.run(60);
	CHECK(duel.get_health() == health - 5.0f);
	// what comes from another machine may be nonsense
	duel.simulation.set_input(0, {.attacks = true, .aim = {std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f}});
	duel.run(60);
	CHECK(std::isfinite(duel.simulation.get_player(0).yaw));
}

TEST_CASE("dead players do nothing")
{
	Duel duel;
	duel.simulation.kill_player(0);
	duel.simulation.set_input(0, {.direction = {1.0f, 0.0f}, .attacks = true});
	const float health = duel.get_health();
	duel.run(120);
	CHECK(duel.simulation.get_player(0).is_dead);
	CHECK(glm::length(glm::vec2(duel.simulation.get_player(0).position)) < 0.05f);
	CHECK(duel.get_health() == health);
}

TEST_CASE("barriers stop a player, but not a look")
{
	TestLevel level;
	level.add_box({0.2f, 10.0f, 5.0f}, {3.0f, 0.0f, 0.0f});
	level.placements.back().is_barrier = true;
	sim::Collision collision(level);
	CHECK_FALSE(collision.cast_ray({0.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f}, 10.0f));
	CHECK_FALSE(collision.cast_sphere({0.0f, 0.0f, 1.0f}, 0.2f, {1.0f, 0.0f, 0.0f}, 10.0f));
	sim::Simulation simulation(collision);
	simulation.add_player({0.0f, 0.0f, 0.1f}, 0.0f);
	simulation.set_input(0, {.direction = {1.0f, 0.0f}});
	for (int i = 0; i < 3 * int(sim::ticks_per_second); i++) simulation.tick();
	CHECK(simulation.get_player(0).position.x > 2.0f);
	CHECK(simulation.get_player(0).position.x < 3.0f);
}

TEST_CASE("whoever flies goes where they look, through everything")
{
	TestLevel level;
	level.add_box({2.0f, 2.0f, 8.0f}, {0.0f, 5.0f, 0.0f});
	sim::Collision collision(level);
	sim::Simulation simulation(collision);
	simulation.add_player({0.0f, 0.0f, 0.1f}, 0.0f);
	simulation.set_flying(0, true);
	simulation.set_input(0, {.direction = {0.0f, 1.0f}, .aim = {0.0f, 1.0f, 1.0f}});
	run(simulation, 1.0f);
	const glm::vec3 position = simulation.get_player(0).position;
	CHECK(position.y > 10.0f);
	CHECK(position.z == Approx(position.y + 0.1f).margin(0.01));
	// it stays there
	simulation.set_input(0, {});
	run(simulation, 1.0f);
	CHECK(simulation.get_player(0).position.z == Approx(position.z));
	simulation.set_flying(0, false);
	run(simulation, 1.0f);
	CHECK(simulation.get_player(0).position.z < position.z - 1.0f);
}

TEST_CASE("players swim where the water is deep")
{
	TestLevel level;
	// eight meters above the ground that is there anyway; it is deep up to y = 10, then there is a beach
	level.meshes.push_back(make_box({40.0f, 40.0f, 4.0f}));
	level.placements.push_back({.mesh = level.meshes.size() - 1, .is_water = true, .name = {}});
	level.add_box({40.0f, 10.0f, 3.5f}, {0.0f, 15.0f, 0.0f});
	sim::Collision collision(level);
	CHECK(collision.find_water_height({0.0f, 0.0f, 1.0f}).value_or(-1.0f) == Approx(4.0f).margin(0.02));
	CHECK_FALSE(collision.find_water_height({0.0f, 0.0f, 4.5f}));
	CHECK_FALSE(collision.find_water_height({100.0f, 0.0f, 1.0f}));
	sim::Simulation simulation(collision);
	simulation.add_player({0.0f, 0.0f, 8.0f}, 0.0f);
	run(simulation, 4.0f);
	CHECK(simulation.get_player(0).is_swimming);
	CHECK(simulation.get_player(0).position.z == Approx(2.6f).margin(0.1));
	// ashore: one has to jump onto the step
	simulation.set_input(0, {.direction = {0.0f, 1.0f}});
	run(simulation, 4.0f);
	CHECK(simulation.get_player(0).is_swimming);
	CHECK(simulation.get_player(0).position.y > 8.0f);
	simulation.set_input(0, {.direction = {0.0f, 1.0f}, .jumps = true});
	run(simulation, 1.0f);
	CHECK_FALSE(simulation.get_player(0).is_swimming);
	CHECK(simulation.get_player(0).position.z == Approx(3.5f).margin(0.1));
}

TEST_CASE("the water stops a long fall")
{
	TestLevel level;
	level.placements.front().transform = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, -31.0f));
	level.meshes.push_back(make_box({40.0f, 40.0f, 30.0f}));
	level.placements.push_back({.mesh = level.meshes.size() - 1, .transform = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, -30.0f)), .is_water = true, .name = {}});
	sim::Collision collision(level);
	sim::Simulation simulation(collision);
	simulation.add_player({0.0f, 0.0f, 80.0f}, 0.0f);
	float lowest = 0.0f;
	for (int i = 0; i < 20 * sim::ticks_per_second; i++)
	{
		simulation.tick();
		lowest = std::min(lowest, simulation.get_player(0).position.z);
	}
	CHECK(lowest < -2.0f);
	CHECK(lowest > -10.0f);
	CHECK(simulation.get_player(0).position.z == Approx(-1.4f).margin(0.1));
}

TEST_CASE("dragons fly, and only they are stopped by some walls")
{
	TestLevel level;
	level.add_box({40.0f, 1.0f, 40.0f}, {0.0f, 14.0f, 0.0f});
	level.placements.back().is_dragon_wall = true;
	sim::Collision collision(level);
	sim::Simulation simulation(collision);
	simulation.add_player({0.0f, 0.0f, 0.1f}, 0.0f);
	run(simulation, 0.5f);
	REQUIRE(simulation.set_dragon(0, true));
	CHECK(simulation.get_player(0).position.z > 2.0f);
	run(simulation, 1.0f);
	// it hovers
	const float height = simulation.get_player(0).position.z;
	run(simulation, 1.0f);
	CHECK(simulation.get_player(0).position.z == Approx(height).margin(0.05));
	simulation.set_input(0, {.climb = 1.0f});
	run(simulation, 1.0f);
	CHECK(simulation.get_player(0).position.z > height + 3.0f);
	simulation.set_input(0, {.direction = {0.0f, 1.0f}, .aim = {0.0f, 1.0f, 0.0f}});
	run(simulation, 3.0f);
	CHECK(simulation.get_player(0).position.y == Approx(11.8f).margin(0.2));
	// as a human, one falls down and walks through it
	REQUIRE(simulation.set_dragon(0, false));
	run(simulation, 4.0f);
	CHECK(simulation.get_player(0).position.y > 15.0f);
	CHECK(simulation.get_player(0).position.z < 1.0f);
}

TEST_CASE("nobody becomes a dragon below a ceiling")
{
	TestLevel level;
	level.add_box({40.0f, 40.0f, 1.0f}, {0.0f, 0.0f, 3.5f});
	sim::Collision collision(level);
	sim::Simulation simulation(collision);
	simulation.add_player({0.0f, 0.0f, 0.1f}, 0.0f);
	run(simulation, 0.5f);
	CHECK_FALSE(simulation.set_dragon(0, true));
	CHECK_FALSE(simulation.get_player(0).is_dragon);
}

TEST_CASE("a platform takes along who stands on it")
{
	TestLevel level;
	level.add_box({4.0f, 4.0f, 0.5f}, {0.0f, 0.0f, 0.0f});
	level.placements.back().name = "item/platform";
	sim::Collision collision(level);
	sim::Simulation simulation(collision);
	simulation.add_player({0.0f, 0.0f, 0.6f}, 0.0f);
	run(simulation, 0.5f);
	const glm::vec3 start = simulation.get_player(0).position;
	CHECK(collision.is_standing_on("item/platform", start));
	CHECK_FALSE(collision.is_standing_on("item/other", start));
	CHECK_FALSE(collision.is_standing_on("item/platform", {5.0f, 0.0f, 0.0f}));
	// up and sideways, then down again
	for (const float direction : {1.0f, -1.0f})
	{
		for (int i = 0; i < 2 * sim::ticks_per_second; i++)
		{
			const glm::vec3 way = glm::vec3(1.0f, 0.0f, 3.0f) * direction / float(sim::ticks_per_second);
			REQUIRE(collision.is_standing_on("item/platform", simulation.get_player(0).position));
			simulation.carry_player(0, way);
			collision.move("item/platform", way);
			simulation.tick();
			REQUIRE(simulation.get_player(0).is_on_ground);
		}
		if (direction > 0.0f) CHECK(simulation.get_player(0).position.z == Approx(start.z + 6.0f).margin(0.05));
	}
	CHECK(glm::distance(simulation.get_player(0).position, start) < 0.05f);
}

TEST_CASE("a jump to the side is a roll")
{
	const TestLevel level;
	sim::Collision collision(level);
	sim::Simulation simulation(collision);
	simulation.add_player({0.0f, 0.0f, 0.1f}, 0.0f);
	run(simulation, 0.5f);
	const glm::vec3 aim(0.0f, 1.0f, 0.0f);
	simulation.set_input(0, {.direction = {1.0f, 0.0f}, .jumps = true, .aim = aim});
	simulation.tick();
	CHECK(simulation.is_rolling(0));
	CHECK(simulation.get_player(0).animation == "jump_r");
	simulation.set_input(0, {.attacks = true, .aim = aim});
	run(simulation, 0.4f);
	CHECK(simulation.is_rolling(0));
	run(simulation, 0.4f);
	CHECK_FALSE(simulation.is_rolling(0));
	CHECK(simulation.get_player(0).animation.empty());
	CHECK(simulation.get_player(0).position.x > 4.0f);
	CHECK(simulation.get_player(0).position.z == Approx(0.0f).margin(0.05));
	CHECK(simulation.get_player(0).yaw == Approx(0.0f).margin(0.01));
	// forwards, it is a usual jump
	simulation.set_input(0, {.direction = {0.0f, 1.0f}, .jumps = true, .aim = aim});
	run(simulation, 0.2f);
	CHECK_FALSE(simulation.is_rolling(0));
	CHECK(simulation.get_player(0).position.z > 0.5f);
}

TEST_CASE("swimmers can jump out of the water")
{
	TestLevel level;
	level.meshes.push_back(make_box({40.0f, 40.0f, 4.0f}));
	level.placements.push_back({.mesh = level.meshes.size() - 1, .is_water = true, .name = {}});
	sim::Collision collision(level);
	sim::Simulation simulation(collision);
	simulation.add_player({0.0f, 0.0f, 2.6f}, 0.0f);
	run(simulation, 3.0f);
	REQUIRE(simulation.get_player(0).is_swimming);
	simulation.set_input(0, {.direction = {0.0f, 1.0f}, .jumps = true});
	float highest = 0.0f;
	for (int i = 0; i < 60; i++)
	{
		simulation.tick();
		highest = std::max(highest, simulation.get_player(0).position.z);
	}
	CHECK(highest > 4.3f);
	run(simulation, 3.0f);
	CHECK(simulation.get_player(0).is_swimming);
}

TEST_CASE("another simulation finds out where a player will be")
{
	TestLevel level;
	level.add_box({2.0f, 2.0f, 2.0f}, {0.0f, 6.0f, 0.0f});
	sim::Collision collision(level);
	sim::Simulation simulation(collision);
	simulation.add_player({0.0f, 0.0f, 0.1f}, 0.0f);
	sim::Simulation predictor(collision);
	predictor.add_player({20.0f, 20.0f, 0.0f}, 0.0f);
	// beginning to run, on the way, in a jump, and at the wall
	constexpr int ahead = 6;
	for (int i = 0; i < 150; i++)
	{
		// back again before the floor ends
		const sim::PlayerInput input{.direction = i < 45 ? glm::vec2(0.3f, 0.9f) : glm::vec2(0.0f, -0.2f), .jumps = i == 60};
		predictor.set_state(0, simulation.get_player(0));
		sim::Simulation* const both[]{&predictor, &simulation};
		for (sim::Simulation* const one : both)
		{
			for (int j = 0; j < ahead; j++)
			{
				one->set_input(0, {.direction = input.direction, .jumps = input.jumps && j == 0});
				one->tick();
			}
		}
		CHECK(glm::distance(predictor.get_player(0).position, simulation.get_player(0).position) < 0.02f);
		CHECK(predictor.get_player(0).is_on_ground == simulation.get_player(0).is_on_ground);
	}
}
