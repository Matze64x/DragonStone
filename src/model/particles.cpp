#include "model/particles.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace model
{
namespace
{
// more would only cost time; none of the game's sources needs that many
constexpr std::size_t max_count = 1500;

float get_scale(const glm::mat4& matrix)
{
	return glm::length(glm::vec3(matrix[0]));
}

glm::vec3 turn(const glm::mat4& matrix, glm::vec3 direction)
{
	const glm::vec3 turned = glm::mat3(matrix) * direction;
	const float length = glm::length(turned);
	return length > 0.0f ? turned / length * glm::length(direction) : turned;
}
} // namespace

float Curve::get(float seconds) const
{
	if (keys.empty()) return value;
	const float duration = stop_time - start_time;
	float now = seconds;
	if (duration > 0.0f) now = start_time + (repeats ? std::fmod(seconds, duration) : std::min(seconds, duration));
	const auto next = std::ranges::upper_bound(keys, now, {}, &Key::time);
	if (next == keys.begin()) return keys.front().value;
	const Key& last = *(next - 1);
	if (next == keys.end() || has_steps) return last.value;
	const float part = (now - last.time) / std::max(next->time - last.time, 0.0001f);
	return last.value + (next->value - last.value) * part;
}

float ParticleCloud::roll()
{
	return std::uniform_real_distribution<float>(-1.0f, 1.0f)(random);
}

void ParticleCloud::begin(const glm::mat4& emitter, float emitter_scale)
{
	const auto choose = [&](glm::vec2 value) { return value.x + value.y * 0.5f * roll(); };
	glm::vec3 start(0.0f);
	switch (source->shape)
	{
		case ParticleSource::Shape::Box: start = source->size * 0.5f * glm::vec3(roll(), roll(), roll()); break;
		case ParticleSource::Shape::Cylinder:
		{
			// evenly over the area
			const float distance = source->size.x * std::sqrt(std::abs(roll()));
			const float angle = roll() * std::numbers::pi_v<float>;
			start = glm::vec3(std::cos(angle) * distance, std::sin(angle) * distance, source->size.y * 0.5f * roll());
			break;
		}
		case ParticleSource::Shape::Sphere:
			do start = glm::vec3(roll(), roll(), roll());
			while (glm::dot(start, start) > 1.0f);
			start *= source->size.x;
			break;
		case ParticleSource::Shape::Mesh:
			if (!source->points.empty()) start = source->points[std::uniform_int_distribution<std::size_t>(0, source->points.size() - 1)(random)];
			break;
	}
	const float declination = source->declination.x + source->declination.y * roll();
	const float planar_angle = source->planar_angle.x + source->planar_angle.y * roll();
	const glm::vec3 direction(std::sin(declination) * std::cos(planar_angle), std::sin(declination) * std::sin(planar_angle), std::cos(declination));
	Particle particle;
	particle.position = glm::vec3(emitter * glm::vec4(start, 1.0f));
	particle.velocity = turn(emitter, direction) * choose(source->speed) * emitter_scale;
	particle.life = std::max(choose(source->seconds), 0.01f);
	particle.radius = std::max(choose(source->radius), 0.0f);
	particle.angle = source->angle.x + source->angle.y * roll();
	particle.spin = choose(source->spin) * (source->has_random_spin && roll() < 0.0f ? -1.0f : 1.0f);
	particles.push_back(particle);
}

void ParticleCloud::update(const glm::mat4& transform, std::span<const glm::mat4> nodes, float seconds)
{
	const glm::mat4 system = transform * nodes[source->node];
	place = system;
	scale = get_scale(system);
	// everything happens in the space of the particles
	const glm::mat4 from_model = source->is_in_world ? transform : glm::inverse(nodes[source->node]);
	time += seconds;

	std::erase_if(particles, [&](Particle& particle)
	{
		particle.age += seconds;
		return particle.age >= particle.life;
	});
	for (const ParticleSource::Gravity& gravity : source->gravities)
	{
		const glm::mat4 center = from_model * nodes[gravity.node];
		const glm::vec3 position(center[3]);
		const glm::vec3 axis = turn(center, gravity.axis);
		const float unit = get_scale(center);
		for (Particle& particle : particles)
		{
			const glm::vec3 way = position - particle.position;
			const float distance = glm::length(way);
			float strength = gravity.strength * unit;
			if (gravity.decay != 0.0f) strength *= std::exp(-gravity.decay * (gravity.is_spherical ? distance : std::abs(glm::dot(way, axis))) / std::max(unit, 0.0001f));
			if (!gravity.is_spherical) particle.velocity += axis * strength * seconds;
			else if (distance > 0.0001f) particle.velocity += way / distance * strength * seconds;
			// gusts
			constexpr float gust_strength = 100.0f;
			if (gravity.turbulence > 0.0f) particle.velocity += glm::vec3(roll(), roll(), roll()) * gravity.turbulence * gust_strength * unit * std::sqrt(seconds);
		}
	}
	for (const ParticleSource::Drag& drag : source->drags)
	{
		const glm::vec3 axis = turn(from_model * nodes[drag.node], drag.axis);
		// that part of the speed is lost in each of the original's steps
		constexpr float steps_per_second = 30.0f;
		const float rest = std::pow(1.0f - std::clamp(drag.part, 0.0f, 1.0f), seconds * steps_per_second);
		for (Particle& particle : particles) particle.velocity -= axis * glm::dot(particle.velocity, axis) * (1.0f - rest);
	}
	for (Particle& particle : particles)
	{
		particle.position += particle.velocity * seconds;
		particle.angle += particle.spin * seconds;
	}

	if (is_stopped || source->activity.get(time) <= 0.0f)
	{
		waiting = 0.0f;
		return;
	}
	const glm::mat4 emitter = from_model * nodes[source->emitter_node];
	const float emitter_scale = get_scale(emitter);
	waiting += std::max(source->rate.get(time), 0.0f) * seconds;
	for (; waiting >= 1.0f; waiting -= 1.0f)
	{
		if (particles.size() < max_count) begin(emitter, emitter_scale);
	}
}

void ParticleCloud::collect(std::vector<ParticleSprite>& sprites) const
{
	for (const Particle& particle : particles)
	{
		float size = 1.0f;
		if (source->grow_seconds > 0.0f) size = std::min(particle.age / source->grow_seconds, 1.0f);
		if (source->fade_seconds > 0.0f) size = std::min(size, (particle.life - particle.age) / source->fade_seconds);
		glm::vec4 color = source->color;
		if (!source->color_keys.empty())
		{
			const float now = particle.age / particle.life;
			const auto next = std::ranges::upper_bound(source->color_keys, now, {}, &ParticleSource::ColorKey::time);
			if (next == source->color_keys.begin()) color = next->color;
			else if (next == source->color_keys.end()) color = source->color_keys.back().color;
			else color = glm::mix((next - 1)->color, next->color, (now - (next - 1)->time) / std::max(next->time - (next - 1)->time, 0.0001f));
		}
		if (size <= 0.0f || color.a <= 0.0f) continue;
		sprites.push_back({.position = source->is_in_world ? particle.position : glm::vec3(place * glm::vec4(particle.position, 1.0f)), .radius = particle.radius * size * scale, .color = color, .angle = particle.angle});
	}
}
} // namespace model
