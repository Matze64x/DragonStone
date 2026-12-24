#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <tuple>
#include <vector>

#include <glm/glm.hpp>

#include "model/model.hpp"
#include "model/particles.hpp"
#include "render/renderer.hpp"

namespace app
{
// The particles of what is in a level, as far as they are close enough to be seen.
class ParticleScene
{
public:
	// it has to outlive it
	explicit ParticleScene(render::Renderer& renderer) : renderer(renderer) {}

	void clear();
	// The number is that of the renderer. The model has to stay until clear().
	void add_model(uint32_t number, const model::Model& model);
	// once per frame
	void update(std::span<const render::ModelInstance> instances, glm::vec3 camera_position, float seconds);
	// valid until the next update
	std::span<const render::ParticleBatch> get_batches() const { return batches; }

private:
	struct Source
	{
		const model::ParticleSource* source = nullptr;
		uint32_t texture = 0;
		bool is_additive = false;
		bool ignores_alpha = false;
	};
	// the model and where it is, as the instances have no names
	using Key = std::tuple<uint32_t, float, float, float>;
	struct Place
	{
		std::vector<model::ParticleCloud> clouds;
		bool is_present = false;
	};

	render::Renderer& renderer;
	std::map<uint32_t, std::vector<Source>> sources;
	std::map<Key, Place> places;
	std::vector<std::vector<model::ParticleSprite>> sprites;
	std::vector<render::ParticleBatch> batches;
	uint32_t next_seed = 1;
};
} // namespace app
