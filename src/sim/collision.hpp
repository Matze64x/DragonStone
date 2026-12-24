#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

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

	// takes away or brings back everything with this name; see SolidPlacement
	void set_solid(const std::string& name, bool is_solid);
	// moves everything with this name
	void move(const std::string& name, glm::vec3 way);
	// whether somebody whose feet are there stands on something with this name
	bool is_standing_on(const std::string& name, glm::vec3 feet) const;
	// how far one can look from there before something is in the way; none if nothing is
	std::optional<float> cast_ray(glm::vec3 start, glm::vec3 direction, float max_distance) const;
	// the same for a ball
	std::optional<float> cast_sphere(glm::vec3 start, float radius, glm::vec3 direction, float max_distance) const;
	// The texture of what is below, among those of the geometry; empty if there is nothing.
	const std::string& find_ground_texture(glm::vec3 position) const;
	// the height of the water's surface there; none if the feet aren't in water
	std::optional<float> find_water_height(glm::vec3 feet) const;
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
	std::vector<std::string> textures;
	// the numbers of the bodies in the library
	std::unordered_multimap<std::string, uint32_t> named_bodies;
};
} // namespace sim
