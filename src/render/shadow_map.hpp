#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include <glm/glm.hpp>

#include "render/view.hpp"
#include "vkte/engine.hpp"

namespace render
{
constexpr std::size_t cascade_count = 4;
constexpr vk::Format shadow_format = vk::Format::eD32Sfloat;

// What the sun sees, in several images: the first one is sharp and only for what is close to the camera, each further one is for a larger part.
class ShadowMap
{
public:
	struct Cascade
	{
		glm::mat4 view_projection{1.0f};
		vkte::ImageHandle image;
		// in units of the world
		float texel_size = 0.0f;
		// in the depth of the image
		float bias = 0.0f;
	};

	void construct(vkte::MemoryManager& memory_manager);
	void destruct(vkte::MemoryManager& memory_manager);
	// for the next frame
	void update(const View& view);
	const std::array<Cascade, cascade_count>& get_cascades() const { return cascades; }
	// what is drawn in between goes into the image of the cascade
	void begin(vkte::MemoryManager& memory_manager, vk::CommandBuffer cb, std::size_t cascade) const;
	void end(vkte::MemoryManager& memory_manager, vk::CommandBuffer cb, std::size_t cascade) const;

private:
	std::array<Cascade, cascade_count> cascades;
};
} // namespace render
