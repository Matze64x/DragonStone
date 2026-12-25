#include "app/own_effects.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <numbers>
#include <string_view>
#include <utility>
#include <vector>

#include "formats/text.hpp"

namespace app
{
namespace
{
using model::ParticleSource;
using Blend = model::Material::Blend;
using ColorKeys = std::vector<ParticleSource::ColorKey>;
constexpr float pi = std::numbers::pi_v<float>;
constexpr uint32_t picture_size = 128;

// a number between 0 and 1 that looks random, but is always the same for a place
float get_noise(int x, int y, uint32_t seed)
{
	uint32_t value = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u + seed * 2246822519u;
	value = (value ^ (value >> 13u)) * 1274126177u;
	return float((value ^ (value >> 16u)) & 0xffffu) / 65535.0f;
}

float get_smooth_noise(glm::vec2 place, uint32_t seed)
{
	const glm::vec2 corner = glm::floor(place);
	const glm::vec2 part = glm::smoothstep(glm::vec2(0.0f), glm::vec2(1.0f), place - corner);
	const int x = int(corner.x);
	const int y = int(corner.y);
	return glm::mix(glm::mix(get_noise(x, y, seed), get_noise(x + 1, y, seed), part.x), glm::mix(get_noise(x, y + 1, seed), get_noise(x + 1, y + 1, seed), part.x), part.y);
}

// clouds: coarse shapes with finer ones on top, from 0 to 1
float get_clouds(glm::vec2 place, uint32_t seed)
{
	float sum = 0.0f;
	float strength = 0.5f;
	for (uint32_t i = 0; i < 5; i++)
	{
		sum += get_smooth_noise(place, seed + i) * strength;
		place = glm::vec2(place.x * 1.6f - place.y * 1.2f, place.x * 1.2f + place.y * 1.6f) + 17.0f;
		strength *= 0.5f;
	}
	return sum / 0.97f;
}

// The function tells how opaque and how bright a place is, whose coordinates go from -1 to 1.
template<class Function>
model::Texture make_picture(const std::string& name, const Function& function)
{
	auto pixels = std::make_shared<formats::NifPixels>();
	std::vector<glm::vec2> values(std::size_t(picture_size) * picture_size);
	for (uint32_t y = 0; y < picture_size; y++)
	{
		for (uint32_t x = 0; x < picture_size; x++)
		{
			const glm::vec2 place = (glm::vec2(float(x), float(y)) + 0.5f) / float(picture_size) * 2.0f - 1.0f;
			// nothing may be left at the edges
			const float border = 1.0f - glm::smoothstep(0.85f, 1.0f, glm::length(place));
			const glm::vec2 value = function(place);
			values[std::size_t(y) * picture_size + x] = glm::clamp(glm::vec2(value.x * border, value.y), 0.0f, 1.0f);
		}
	}
	for (uint32_t size = picture_size; size > 0; size /= 2)
	{
		pixels->levels.push_back({.width = size, .height = size, .offset = pixels->data.size(), .byte_size = std::size_t(size) * size * 4});
		for (const glm::vec2 value : values)
		{
			const std::byte brightness = std::byte(std::lround(value.y * 255.0f));
			for (const std::byte channel : {brightness, brightness, brightness, std::byte(std::lround(value.x * 255.0f))}) pixels->data.push_back(channel);
		}
		std::vector<glm::vec2> smaller(std::size_t(size / 2) * (size / 2));
		for (uint32_t y = 0; y < size / 2; y++)
		{
			for (uint32_t x = 0; x < size / 2; x++)
			{
				const std::size_t first = std::size_t(y) * 2 * size + std::size_t(x) * 2;
				smaller[std::size_t(y) * (size / 2) + x] = (values[first] + values[first + 1] + values[first + size] + values[first + size + 1]) / 4.0f;
			}
		}
		values = std::move(smaller);
	}
	return {.name = "own " + name, .pixels = std::move(pixels), .repeats_u = false, .repeats_v = false};
}

const model::Texture& get_glow()
{
	static const model::Texture picture = make_picture("glow", [](glm::vec2 place) { const float rest = std::max(1.0f - glm::length(place), 0.0f); return glm::vec2(rest * rest * (0.6f + 0.4f * rest), 1.0f); });
	return picture;
}

const model::Texture& get_flame()
{
	static const model::Texture picture = make_picture("flame", [](glm::vec2 place)
	{
		const float clouds = get_clouds(place * 2.6f + 40.0f, 3);
		const float rest = std::max(1.0f - glm::length(place) * (0.75f + 0.7f * get_clouds(place * 1.7f + 9.0f, 11)), 0.0f);
		return glm::vec2(glm::smoothstep(0.05f, 0.75f, rest * (0.45f + clouds)), 0.55f + 0.45f * glm::smoothstep(0.3f, 0.7f, clouds));
	});
	return picture;
}

// flames that stand upright: wide and dense at the lower end, with several tips
model::Texture make_tongue(const std::string& name, uint32_t seed)
{
	return make_picture(name, [&](glm::vec2 place)
	{
		// from the lower end to the upper one
		const float height = std::clamp((0.9f - place.y) / 1.75f, 0.0f, 1.0f);
		const float sway = (get_clouds({place.y * 1.5f + 30.0f, float(seed)}, seed) - 0.5f) * 1.1f * height;
		const float licks = get_clouds({place.x * 5.5f + 20.0f, place.y * 1.7f + 50.0f}, seed + 7);
		const float width = 0.62f * std::pow(1.0f - height, 0.65f);
		const float distance = std::abs(place.x - sway) / std::max(width, 0.01f);
		const float density = (1.15f - distance) * (0.35f + 1.3f * licks) - height * 0.55f;
		return glm::vec2(glm::smoothstep(0.0f, 0.6f, density) * glm::smoothstep(0.0f, 0.12f, height), 0.5f + 0.5f * glm::smoothstep(0.1f, 0.8f, density));
	});
}

const model::Texture& get_tongue(bool is_other)
{
	static const model::Texture first = make_tongue("tongue 1", 61);
	static const model::Texture second = make_tongue("tongue 2", 97);
	return is_other ? second : first;
}

const model::Texture& get_smoke()
{
	static const model::Texture picture = make_picture("smoke", [](glm::vec2 place)
	{
		const float clouds = get_clouds(place * 2.1f + 80.0f, 29);
		const float rest = std::max(1.0f - glm::length(place) * (0.8f + 0.5f * get_clouds(place * 1.4f + 5.0f, 37)), 0.0f);
		// lighter above, as if the sky lit it
		return glm::vec2(glm::smoothstep(0.0f, 0.8f, rest * (0.3f + clouds)), 0.45f + 0.35f * clouds - 0.2f * place.y);
	});
	return picture;
}

const model::Texture& get_ring()
{
	static const model::Texture picture = make_picture("ring", [](glm::vec2 place)
	{
		const float distance = (glm::length(place) - 0.72f) / 0.13f;
		return glm::vec2(std::exp(-distance * distance) * (0.6f + 0.5f * get_clouds(place * 4.0f + 20.0f, 51)), 1.0f);
	});
	return picture;
}

const model::Texture& get_star()
{
	static const model::Texture picture = make_picture("star", [](glm::vec2 place)
	{
		const float glow = std::max(1.0f - glm::length(place), 0.0f);
		const float rays = std::exp(-std::abs(place.x) * 26.0f) * std::exp(-std::abs(place.y) * 3.5f) + std::exp(-std::abs(place.y) * 26.0f) * std::exp(-std::abs(place.x) * 3.5f);
		return glm::vec2(glow * glow * glow + rays * glow, 1.0f);
	});
	return picture;
}

// Particles that fly in all directions, one meter large. The caller changes what is different.
ParticleSource make_source(uint32_t node)
{
	ParticleSource source;
	source.node = source.emitter_node = node;
	source.shape = ParticleSource::Shape::Sphere;
	source.declination = {pi / 2.0f, pi / 2.0f};
	source.planar_angle = {0.0f, pi};
	source.angle = {0.0f, pi};
	source.has_random_spin = true;
	return source;
}

// so many at once at the beginning, and none afterwards
model::Curve make_burst(float count)
{
	constexpr float seconds = 0.06f;
	return {.value = 0.0f, .keys = {{0.0f, count / seconds}, {seconds, 0.0f}}, .has_steps = true, .repeats = false};
}

void add_drag(ParticleSource& source, float part)
{
	for (const glm::vec3 axis : {glm::vec3(1.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(0.0f, 0.0f, 1.0f)}) source.drags.push_back({.node = source.node, .axis = axis, .part = part});
}

// up if it is positive
void add_lift(ParticleSource& source, float strength, float turbulence = 0.0f)
{
	source.gravities.push_back({.node = source.node, .axis = glm::vec3(0.0f, 0.0f, 1.0f), .strength = strength, .turbulence = turbulence});
}

class Builder
{
public:
	explicit Builder(model::Model& model) : model(model), node(uint32_t(model.nodes.size()))
	{
		// in meters, whatever the others are in
		model.nodes.push_back({.name = "own"});
	}

	uint32_t get_node() const { return node; }

	void add(ParticleSource source, const model::Texture& picture, Blend blend)
	{
		model::Material material;
		material.color = picture;
		material.blend = blend;
		model.particles.push_back({.source = std::move(source), .material = std::move(material)});
	}

	// a light in the air that stays where the effect is
	void add_glow(float radius, float seconds, ColorKeys colors, float rate, const model::Texture& picture)
	{
		ParticleSource source = make_source(node);
		source.is_in_world = false;
		source.rate.value = rate;
		source.radius = {radius, radius * 0.25f};
		source.seconds = {seconds, 0.0f};
		source.spin = {1.5f, 1.0f};
		source.color_keys = std::move(colors);
		add(std::move(source), picture, Blend::Additive);
	}

	// all at once, once
	void add_flash(float radius, float seconds, ColorKeys colors, const model::Texture& picture, bool grows)
	{
		ParticleSource source = make_source(node);
		source.is_in_world = false;
		source.rate = make_burst(1.5f);
		source.radius = {radius, 0.0f};
		source.seconds = {seconds, 0.0f};
		if (grows) source.grow_seconds = seconds;
		source.color_keys = std::move(colors);
		add(std::move(source), picture, Blend::Additive);
	}

	// what glows and falls down
	void add_embers(model::Curve rate, float speed, float seconds, float radius, ColorKeys colors)
	{
		ParticleSource source = make_source(node);
		source.rate = std::move(rate);
		source.size = glm::vec3(0.1f);
		source.speed = {speed, speed * 1.2f};
		source.seconds = {seconds, seconds};
		source.radius = {radius, radius * 0.8f};
		source.fade_seconds = seconds * 0.5f;
		source.color_keys = std::move(colors);
		add_drag(source, 0.03f);
		add_lift(source, -5.0f, 0.02f);
		add(std::move(source), get_glow(), Blend::Additive);
	}

private:
	model::Model& model;
	uint32_t node;
};

// from white over yellow and red to nothing
ColorKeys make_fire_colors(float alpha)
{
	return {{0.0f, {1.0f, 0.92f, 0.62f, alpha * 0.6f}}, {0.15f, {1.0f, 0.72f, 0.28f, alpha}}, {0.45f, {0.95f, 0.38f, 0.08f, alpha * 0.8f}}, {0.8f, {0.5f, 0.1f, 0.02f, alpha * 0.4f}}, {1.0f, {0.15f, 0.02f, 0.0f, 0.0f}}};
}

// stays hot for longer
ColorKeys make_blast_colors(float alpha)
{
	return {{0.0f, {1.0f, 0.9f, 0.6f, alpha}}, {0.2f, {1.0f, 0.66f, 0.22f, alpha}}, {0.55f, {1.0f, 0.36f, 0.06f, alpha * 0.9f}}, {0.85f, {0.7f, 0.16f, 0.03f, alpha * 0.4f}}, {1.0f, {0.3f, 0.04f, 0.0f, 0.0f}}};
}

ColorKeys make_smoke_colors(float alpha)
{
	return {{0.0f, {0.6f, 0.36f, 0.2f, 0.0f}}, {0.2f, {0.42f, 0.33f, 0.28f, alpha}}, {0.5f, {0.4f, 0.37f, 0.35f, alpha * 0.6f}}, {1.0f, {0.46f, 0.45f, 0.44f, 0.0f}}};
}

// a ball of fire with a tail; the size is that of the ball in meters
void add_fireball(model::Model& model, float size)
{
	Builder builder(model);
	// in a large one, more flames lie over each other
	const float strength = std::pow(0.42f / size, 0.8f);
	{
		ParticleSource smoke = make_source(builder.get_node());
		smoke.size = glm::vec3(size * 0.25f);
		smoke.rate.value = 45.0f;
		smoke.speed = {0.25f, 0.3f};
		smoke.seconds = {1.3f, 0.7f};
		smoke.radius = {size * 1.15f, size * 0.7f};
		smoke.grow_seconds = 0.9f;
		smoke.spin = {0.7f, 0.6f};
		smoke.color_keys = make_smoke_colors(0.4f);
		add_lift(smoke, 0.7f, 0.01f);
		builder.add(std::move(smoke), get_smoke(), Blend::Alpha);
	}
	{
		ParticleSource tail = make_source(builder.get_node());
		tail.size = glm::vec3(size * 0.35f);
		tail.rate.value = 170.0f;
		tail.speed = {size * 0.8f, size};
		tail.seconds = {0.42f, 0.28f};
		tail.radius = {size * 0.85f, size * 0.5f};
		tail.fade_seconds = 0.36f;
		tail.spin = {3.0f, 3.0f};
		tail.color_keys = make_blast_colors(0.45f * strength);
		add_lift(tail, 1.6f, 0.03f);
		builder.add(std::move(tail), get_flame(), Blend::Additive);
	}
	{
		// the ball itself, with flames that turn around in it
		ParticleSource ball = make_source(builder.get_node());
		ball.is_in_world = false;
		ball.size = glm::vec3(size * 0.22f);
		ball.rate.value = 45.0f;
		ball.speed = {size * 0.8f, size * 0.6f};
		ball.seconds = {0.3f, 0.15f};
		ball.radius = {size * 0.8f, size * 0.35f};
		ball.grow_seconds = 0.05f;
		ball.spin = {7.0f, 4.0f};
		ball.color_keys = {{0.0f, {1.0f, 0.85f, 0.45f, 0.0f}}, {0.25f, {1.0f, 0.7f, 0.25f, 0.7f * strength}}, {1.0f, {0.9f, 0.3f, 0.05f, 0.0f}}};
		builder.add(std::move(ball), get_flame(), Blend::Additive);
	}
	builder.add_glow(size * 0.75f, 0.12f, {{0.0f, {1.0f, 0.9f, 0.65f, 0.9f}}, {1.0f, {1.0f, 0.8f, 0.5f, 0.5f}}}, 22.0f, get_glow());
	builder.add_glow(size * 3.2f, 0.2f, {{0.0f, {1.0f, 0.4f, 0.1f, 0.0f}}, {0.5f, {1.0f, 0.4f, 0.1f, 0.16f}}, {1.0f, {1.0f, 0.4f, 0.1f, 0.0f}}}, 14.0f, get_glow());
	builder.add_embers({.value = 60.0f}, size * 3.0f, 0.7f, size * 0.09f, make_fire_colors(1.0f));
}

// the size is the radius of the flames
void add_explosion(model::Model& model, float size)
{
	Builder builder(model);
	{
		ParticleSource smoke = make_source(builder.get_node());
		smoke.size = glm::vec3(size * 0.35f);
		smoke.rate = make_burst(26.0f);
		smoke.speed = {size * 1.6f, size * 1.4f};
		smoke.seconds = {2.2f, 1.2f};
		smoke.radius = {size * 0.75f, size * 0.4f};
		smoke.grow_seconds = 0.8f;
		smoke.spin = {0.5f, 0.5f};
		smoke.color_keys = make_smoke_colors(0.45f);
		add_drag(smoke, 0.09f);
		add_lift(smoke, 1.1f, 0.01f);
		builder.add(std::move(smoke), get_smoke(), Blend::Alpha);
	}
	{
		ParticleSource fire = make_source(builder.get_node());
		fire.size = glm::vec3(size * 0.2f);
		fire.rate = make_burst(80.0f);
		fire.speed = {size * 4.2f, size * 4.0f};
		fire.seconds = {0.85f, 0.5f};
		fire.radius = {size * 0.55f, size * 0.35f};
		fire.grow_seconds = 0.1f;
		fire.spin = {2.0f, 3.0f};
		fire.color_keys = make_blast_colors(0.42f);
		add_drag(fire, 0.16f);
		add_lift(fire, 2.0f, 0.02f);
		builder.add(std::move(fire), get_flame(), Blend::Additive);
	}
	builder.add_flash(size * 2.6f, 0.22f, {{0.0f, {1.0f, 0.85f, 0.55f, 1.0f}}, {0.3f, {1.0f, 0.6f, 0.25f, 0.7f}}, {1.0f, {1.0f, 0.3f, 0.05f, 0.0f}}}, get_glow(), false);
	builder.add_flash(size * 2.4f, 0.35f, {{0.0f, {1.0f, 0.75f, 0.4f, 0.7f}}, {1.0f, {1.0f, 0.3f, 0.05f, 0.0f}}}, get_ring(), true);
	builder.add_embers(make_burst(70.0f), size * 5.0f, 1.1f, size * 0.05f, make_fire_colors(1.0f));
}

struct SpellColors
{
	glm::vec3 core;
	glm::vec3 glow;
};

// a light with a tail, for spells of pure magic
void add_bolt(model::Model& model, float size, const SpellColors& colors)
{
	Builder builder(model);
	ParticleSource tail = make_source(builder.get_node());
	tail.size = glm::vec3(size * 0.15f);
	tail.rate.value = 130.0f;
	tail.speed = {size * 0.4f, size * 0.5f};
	tail.seconds = {0.4f, 0.2f};
	tail.radius = {size * 0.6f, size * 0.3f};
	tail.fade_seconds = 0.4f;
	tail.spin = {4.0f, 3.0f};
	tail.color_keys = {{0.0f, {colors.core, 0.5f}}, {0.3f, {colors.glow, 0.45f}}, {1.0f, {colors.glow * 0.4f, 0.0f}}};
	builder.add(std::move(tail), get_flame(), Blend::Additive);
	builder.add_glow(size * 0.8f, 0.12f, {{0.0f, {colors.core, 0.9f}}, {1.0f, {colors.core, 0.5f}}}, 22.0f, get_star());
	builder.add_glow(size * 3.0f, 0.2f, {{0.0f, {colors.glow, 0.0f}}, {0.5f, {colors.glow, 0.18f}}, {1.0f, {colors.glow, 0.0f}}}, 14.0f, get_glow());
	builder.add_embers({.value = 35.0f}, size * 1.5f, 0.6f, size * 0.12f, {{0.0f, {colors.core, 1.0f}}, {1.0f, {colors.glow, 0.0f}}});
}

void add_burst(model::Model& model, float size, const SpellColors& colors)
{
	Builder builder(model);
	ParticleSource cloud = make_source(builder.get_node());
	cloud.size = glm::vec3(size * 0.1f);
	cloud.rate = make_burst(26.0f);
	cloud.speed = {size * 3.5f, size * 3.0f};
	cloud.seconds = {0.45f, 0.3f};
	cloud.radius = {size * 0.5f, size * 0.3f};
	cloud.spin = {3.0f, 3.0f};
	cloud.color_keys = {{0.0f, {colors.core, 0.6f}}, {0.3f, {colors.glow, 0.5f}}, {1.0f, {colors.glow * 0.3f, 0.0f}}};
	add_drag(cloud, 0.15f);
	builder.add(std::move(cloud), get_flame(), Blend::Additive);
	builder.add_flash(size * 1.8f, 0.18f, {{0.0f, {colors.core, 1.0f}}, {1.0f, {colors.glow, 0.0f}}}, get_star(), false);
	builder.add_flash(size * 1.9f, 0.3f, {{0.0f, {colors.core, 0.6f}}, {1.0f, {colors.glow, 0.0f}}}, get_ring(), true);
	builder.add_embers(make_burst(30.0f), size * 4.0f, 0.7f, size * 0.07f, {{0.0f, {colors.core, 1.0f}}, {1.0f, {colors.glow, 0.0f}}});
}

// a wall of flames around a place
void add_fire_ring(model::Model& model, float radius, float height)
{
	constexpr int point_count = 96;
	Builder builder(model);
	const auto make_ring = [&](float width)
	{
		ParticleSource source = make_source(builder.get_node());
		source.shape = ParticleSource::Shape::Mesh;
		for (int i = 0; i < point_count; i++)
		{
			const float angle = 2.0f * pi * float(i) / float(point_count);
			source.points.push_back({std::cos(angle) * (radius + width * float(i % 3 - 1)), std::sin(angle) * (radius + width * float(i % 3 - 1)), 0.15f});
		}
		return source;
	};
	for (const bool is_other : {false, true})
	{
		ParticleSource fire = make_ring(0.15f);
		for (glm::vec3& point : fire.points) point.z = height * 0.28f;
		fire.rate.value = 170.0f;
		fire.declination = {0.0f, 0.1f};
		fire.speed = {height * 0.6f, height * 0.4f};
		fire.seconds = {0.55f, 0.3f};
		fire.radius = {height * 0.5f, height * 0.3f};
		fire.grow_seconds = 0.12f;
		fire.angle = {0.0f, 0.12f};
		fire.spin = {0.0f, 0.4f};
		fire.color_keys = {{0.0f, {1.0f, 0.62f, 0.2f, 0.0f}}, {0.2f, {1.0f, 0.6f, 0.18f, 0.55f}}, {0.6f, {1.0f, 0.38f, 0.07f, 0.4f}}, {1.0f, {0.6f, 0.1f, 0.02f, 0.0f}}};
		builder.add(std::move(fire), get_tongue(is_other), Blend::Additive);
	}
	ParticleSource smoke = make_ring(0.1f);
	smoke.rate.value = 26.0f;
	smoke.declination = {0.0f, 0.2f};
	smoke.speed = {height * 1.1f, height * 0.4f};
	smoke.seconds = {2.0f, 0.8f};
	smoke.radius = {0.8f, 0.4f};
	smoke.grow_seconds = 1.2f;
	smoke.spin = {0.6f, 0.5f};
	smoke.color_keys = make_smoke_colors(0.25f);
	builder.add(std::move(smoke), get_smoke(), Blend::Alpha);
	ParticleSource embers = make_ring(0.1f);
	embers.rate.value = 45.0f;
	embers.declination = {0.0f, 0.5f};
	embers.speed = {height * 1.6f, height};
	embers.seconds = {1.1f, 0.6f};
	embers.radius = {0.035f, 0.03f};
	embers.fade_seconds = 0.5f;
	embers.color_keys = make_fire_colors(1.0f);
	add_lift(embers, -0.8f, 0.04f);
	builder.add(std::move(embers), get_glow(), Blend::Additive);
}
} // namespace

bool improve_effect(const std::string& file, model::Model& model)
{
	const std::string path = formats::normalize_path(file);
	const std::size_t slash = path.find_last_of('/');
	std::string name = path.substr(slash == std::string::npos ? 0 : slash + 1);
	name = name.substr(0, name.find('.'));
	constexpr SpellColors blue{.core = {0.75f, 0.9f, 1.0f}, .glow = {0.15f, 0.4f, 1.0f}};
	constexpr SpellColors violet{.core = {0.95f, 0.8f, 1.0f}, .glow = {0.55f, 0.15f, 1.0f}};
	const auto is = [&](std::initializer_list<std::string_view> names) { return std::ranges::contains(names, std::string_view(name)); };
	// these are only sparks in the original
	const auto replace = [&] { model.particles.clear(); };
	if (is({"fireball_travel"})) { replace(); add_fireball(model, 0.42f); }
	else if (is({"fireball_travel_medium"})) { replace(); add_fireball(model, 0.6f); }
	else if (is({"fireball_travel_heavy"})) { replace(); add_fireball(model, 1.15f); }
	else if (is({"fireball_impact_small"})) { replace(); add_explosion(model, 0.9f); }
	else if (is({"fireball_impact", "fireball_impact_b"})) { replace(); add_explosion(model, 1.7f); }
	else if (is({"fireball_impact_heavy"})) { replace(); add_explosion(model, 3.2f); }
	else if (is({"arrow_explosive_hit"})) add_explosion(model, 1.3f);
	else if (is({"ringoffire_a"})) { replace(); add_fire_ring(model, 4.6f, 2.0f); }
	else if (is({"magicmissile_projectile"})) add_bolt(model, 0.24f, blue);
	else if (is({"magicmissile_impact"})) add_burst(model, 0.7f, blue);
	else if (is({"magicblast_impact"})) add_burst(model, 1.0f, violet);
	else return false;
	return true;
}
} // namespace app
