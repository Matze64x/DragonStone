#include <algorithm>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include "model/particles.hpp"

namespace
{
using Catch::Approx;

const std::vector<glm::mat4> nodes{glm::mat4(1.0f)};

// ten per second that live for a second and rise by a meter
model::ParticleSource make_source()
{
	model::ParticleSource source{.name = "Smoke", .points = {}, .rate = {.value = 10.0f, .keys = {}}, .speed = {1.0f, 0.0f}};
	source.seconds = {1.0f, 0.0f};
	source.radius = {0.5f, 0.0f};
	return source;
}

std::vector<model::ParticleSprite> run(model::ParticleCloud& cloud, float seconds, const glm::mat4& transform = glm::mat4(1.0f))
{
	constexpr float step = 1.0f / 64.0f;
	for (float time = 0.0f; time < seconds; time += step) cloud.update(transform, nodes, step);
	std::vector<model::ParticleSprite> sprites;
	cloud.collect(sprites);
	return sprites;
}
} // namespace

TEST_CASE("a curve is followed, repeated or kept at its end")
{
	model::Curve curve{.keys = {{.time = 0.0f, .value = 1.0f}, {.time = 2.0f, .value = 3.0f}}, .start_time = 0.0f, .stop_time = 2.0f};
	CHECK(curve.get(1.0f) == Approx(2.0f));
	CHECK(curve.get(3.0f) == Approx(2.0f));
	curve.repeats = false;
	CHECK(curve.get(3.0f) == Approx(3.0f));
	curve.has_steps = true;
	CHECK(curve.get(1.0f) == Approx(1.0f));
	CHECK(model::Curve{.value = 5.0f, .keys = {}}.get(7.0f) == 5.0f);
}

TEST_CASE("particles begin, rise and end")
{
	const model::ParticleSource source = make_source();
	model::ParticleCloud cloud(source, 1);
	const std::vector<model::ParticleSprite> sprites = run(cloud, 3.0f);
	CHECK(sprites.size() >= 9);
	CHECK(sprites.size() <= 11);
	for (const model::ParticleSprite& sprite : sprites)
	{
		CHECK(sprite.position.z >= 0.0f);
		CHECK(sprite.position.z <= 1.01f);
		CHECK(sprite.radius == Approx(0.5f));
	}
	cloud.stop();
	run(cloud, 1.1f);
	CHECK(cloud.is_empty());
}

TEST_CASE("lengths of particles have the scale of the model")
{
	model::ParticleSource source = make_source();
	source.speed = {0.0f, 0.0f};
	source.size = {100.0f, 100.0f, 0.0f};
	model::ParticleCloud cloud(source, 1);
	const glm::mat4 transform = glm::scale(glm::translate(glm::mat4(1.0f), glm::vec3(5.0f, 0.0f, 0.0f)), glm::vec3(0.01f));
	for (const model::ParticleSprite& sprite : run(cloud, 2.0f, transform))
	{
		CHECK(std::abs(sprite.position.x - 5.0f) <= 0.5f);
		CHECK(sprite.radius == Approx(0.005f));
	}
}

TEST_CASE("gravity pulls, colors change and sizes shrink over the life of a particle")
{
	model::ParticleSource source = make_source();
	source.speed = {0.0f, 0.0f};
	source.gravities.push_back({.node = 0, .axis = {0.0f, 0.0f, -1.0f}, .strength = 10.0f});
	source.color_keys = {{.time = 0.0f, .color = {1.0f, 1.0f, 1.0f, 1.0f}}, {.time = 1.0f, .color = {0.0f, 0.0f, 0.0f, 1.0f}}};
	source.fade_seconds = 1.0f;
	model::ParticleCloud cloud(source, 1);
	std::vector<model::ParticleSprite> sprites = run(cloud, 2.0f);
	REQUIRE(sprites.size() > 5);
	std::ranges::sort(sprites, {}, [](const model::ParticleSprite& sprite) { return sprite.position.z; });
	// the lowest one is the oldest one
	CHECK(sprites.front().position.z < -3.0f);
	CHECK(sprites.front().color.r < sprites.back().color.r);
	CHECK(sprites.front().radius < sprites.back().radius);
}

TEST_CASE("particles follow their source only if they aren't in the world")
{
	const glm::mat4 moved = glm::translate(glm::mat4(1.0f), glm::vec3(50.0f, 0.0f, 0.0f));
	for (const bool is_in_world : {true, false})
	{
		model::ParticleSource source = make_source();
		source.is_in_world = is_in_world;
		model::ParticleCloud cloud(source, 1);
		run(cloud, 1.0f);
		cloud.stop();
		cloud.update(moved, nodes, 0.01f);
		std::vector<model::ParticleSprite> sprites;
		cloud.collect(sprites);
		REQUIRE_FALSE(sprites.empty());
		CHECK(sprites.front().position.x == Approx(is_in_world ? 0.0f : 50.0f).margin(0.01));
	}
}
