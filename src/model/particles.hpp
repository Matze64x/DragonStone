#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <vector>

#include <glm/glm.hpp>

// Particles such as flames and smoke, see docs/formats/nif.md. A model has the sources; whoever shows it lets them make particles.
namespace model
{
// a value that changes over time
struct Curve
{
	struct Key
	{
		float time = 0.0f;
		float value = 0.0f;
	};

	// without keys
	float value = 0.0f;
	std::vector<Key> keys;
	// each key's value stays until the next one
	bool has_steps = false;
	bool repeats = true;
	float start_time = 0.0f;
	float stop_time = 0.0f;

	float get(float seconds) const;
};

struct ParticleSource
{
	enum class Shape
	{
		Box,
		Cylinder,
		Sphere,
		// from the vertices of a mesh
		Mesh
	};
	struct ColorKey
	{
		// in parts of a particle's life
		float time = 0.0f;
		glm::vec4 color{1.0f};
	};
	struct Gravity
	{
		uint32_t node = 0;
		glm::vec3 axis{0.0f, 0.0f, 1.0f};
		float strength = 0.0f;
		float decay = 0.0f;
		bool is_spherical = false;
		float turbulence = 0.0f;
	};
	struct Drag
	{
		uint32_t node = 0;
		glm::vec3 axis{0.0f};
		float part = 0.0f;
	};

	std::string name;
	// where the system and what the particles come from are
	uint32_t node = 0;
	uint32_t emitter_node = 0;
	Shape shape = Shape::Box;
	glm::vec3 size{0.0f};
	std::vector<glm::vec3> points;
	// how many begin per second, and whether any do (above 0)
	Curve rate;
	Curve activity{.value = 1.0f, .keys = {}};
	// the first number is the usual value, the second one how much it varies
	glm::vec2 speed{0.0f};
	glm::vec2 declination{0.0f};
	glm::vec2 planar_angle{0.0f};
	glm::vec2 radius{1.0f, 0.0f};
	glm::vec2 seconds{1.0f, 0.0f};
	glm::vec4 color{1.0f};
	// replace that color
	std::vector<ColorKey> color_keys;
	// at the beginning and the end of a life
	float grow_seconds = 0.0f;
	float fade_seconds = 0.0f;
	glm::vec2 angle{0.0f};
	glm::vec2 spin{0.0f};
	bool has_random_spin = false;
	std::vector<Gravity> gravities;
	std::vector<Drag> drags;
	// they stay where they are when their source moves
	bool is_in_world = true;
};

// one that is to be drawn: a square that faces the camera
struct ParticleSprite
{
	glm::vec3 position{0.0f};
	// half of a side
	float radius = 0.0f;
	glm::vec4 color{1.0f};
	float angle = 0.0f;
};

// The particles of one source at one place. Only for the eye, so it doesn't have to be the same everywhere.
class ParticleCloud
{
public:
	// the source has to outlive it
	ParticleCloud(const ParticleSource& source, uint32_t seed) : source(&source), random(seed) {}

	// the matrix leads from the model into the world, the nodes are where they are in the model
	void update(const glm::mat4& transform, std::span<const glm::mat4> nodes, float seconds);
	// No new ones begin anymore.
	void stop() { is_stopped = true; }
	bool is_empty() const { return particles.empty(); }
	void collect(std::vector<ParticleSprite>& sprites) const;

private:
	struct Particle
	{
		// in the world, or in the system's node
		glm::vec3 position{0.0f};
		glm::vec3 velocity{0.0f};
		float age = 0.0f;
		float life = 1.0f;
		float radius = 1.0f;
		float angle = 0.0f;
		float spin = 0.0f;
	};

	const ParticleSource* source = nullptr;
	std::minstd_rand random;
	std::vector<Particle> particles;
	// into the world, at the last update; the scale is that of lengths
	glm::mat4 place{1.0f};
	float scale = 1.0f;
	float time = 0.0f;
	// of a particle that is about to begin
	float waiting = 0.0f;
	bool is_stopped = false;

	// from -1 to 1
	float roll();
	void begin(const glm::mat4& emitter, float emitter_scale);
};
} // namespace model
