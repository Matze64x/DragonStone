#pragma once

#include <memory>
#include <optional>

#include <glm/glm.hpp>

#include "sim/geometry.hpp"

namespace JPH
{
class PhysicsSystem;
}

namespace sim
{
// Everything in a level that one can't walk through.
class Collision
{
public:
	explicit Collision(const Geometry& geometry);
	~Collision();
	Collision(const Collision&) = delete;
	Collision& operator=(const Collision&) = delete;

	// how far one can look from there before something is in the way; none if nothing is
	std::optional<float> cast_ray(glm::vec3 start, glm::vec3 direction, float max_distance) const;
	// the same for a ball
	std::optional<float> cast_sphere(glm::vec3 start, float radius, glm::vec3 direction, float max_distance) const;
	// the lowest place that there is
	float get_lowest_height() const { return lowest_height; }
	JPH::PhysicsSystem& get_system() { return *system; }
	const JPH::PhysicsSystem& get_system() const { return *system; }

private:
	// has to exist before and after everything else of the library
	std::shared_ptr<void> library;
	struct Layers;
	std::unique_ptr<Layers> layers;
	std::unique_ptr<JPH::PhysicsSystem> system;
	float lowest_height = 0.0f;
};
} // namespace sim
