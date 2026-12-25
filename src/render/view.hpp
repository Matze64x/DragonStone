#pragma once

#include <cstdint>
#include <limits>
#include <span>

#include <glm/glm.hpp>

#include "model/model.hpp"
#include "model/particles.hpp"

namespace render
{
// a model somewhere in the world
struct ModelInstance
{
	// what Renderer::add_model() returned
	uint32_t model = 0;
	glm::mat4 transform{1.0f};
	// where its nodes are within the model; have to exist until the frame is recorded
	std::span<const glm::mat4> nodes;
	// By mesh of the model, or none if its materials don't change; have to exist until the frame is recorded as well.
	std::span<const model::MaterialState> materials;
	// it isn't drawn from further away
	float max_distance = std::numeric_limits<float>::max();
	bool casts_shadow = true;
	// it stays where and as it is, so that its shadow doesn't have to be drawn again and again; if it changes nevertheless, all of them are drawn anew
	bool is_still = false;
	// how much its edges glow, from 0 to 1, to point it out
	float highlight = 0.0f;
};

// Particles that look the same.
struct ParticleBatch
{
	// what Renderer::add_particle_texture() returned
	uint32_t texture = 0;
	model::Material::Blend blend = model::Material::Blend::Alpha;
	bool ignores_alpha = false;
	// have to exist until the frame is recorded
	std::span<const model::ParticleSprite> sprites;
};

struct Camera
{
	glm::mat4 view_projection{1.0f};
	glm::vec3 position{0.0f};
};

struct Lamp
{
	glm::vec3 position{0.0f};
	glm::vec3 color{0.0f};
	// full light up to the first one, none from the second one on
	float inner_radius = 0.0f;
	float outer_radius = 0.0f;
};

// Light and air. Colors are linear and may be brighter than 1.
struct Environment
{
	// towards the sun, of length 1
	glm::vec3 sun_direction = glm::normalize(glm::vec3(-0.4f, -0.7f, 0.8f));
	glm::vec3 sun_color{3.0f, 2.8f, 2.4f};
	// what comes from above and from below
	glm::vec3 sky_light{0.45f, 0.52f, 0.62f};
	glm::vec3 ground_light{0.20f, 0.17f, 0.14f};
	glm::vec3 horizon_color{0.55f, 0.62f, 0.70f};
	glm::vec3 zenith_color{0.13f, 0.24f, 0.46f};
	// how much of the light is lost per unit of length; 0 for no fog
	float fog_density = 0.0f;
	// of the sky's picture, in turns; the colors above are used if there is none
	float sky_rotation = 0.0f;
	// up to that far from the camera, things have shadows; 0 for none
	float shadow_distance = 0.0f;
	// what the brightness of the picture is multiplied with
	float exposure = 0.75f;
	float seconds = 0.0f;
	// have to exist until the frame is recorded
	std::span<const Lamp> lamps;
};

// what the picture is multiplied with in the end, in the middle and at the edges
struct Tint
{
	glm::vec3 middle{1.0f};
	glm::vec3 edge{1.0f};
};

struct View
{
	Camera camera;
	Environment environment;
	// has to exist until the frame is recorded
	std::span<const ModelInstance> instances;
	std::span<const ParticleBatch> particles;
	Tint tint;
};
} // namespace render
