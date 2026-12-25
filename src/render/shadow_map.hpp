#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include <glm/glm.hpp>

#include "render/view.hpp"
#include "vkte/engine.hpp"

namespace render
{
constexpr std::size_t cascade_count = 4;
constexpr vk::Format shadow_format = vk::Format::eD32Sfloat;

// What the sun sees, in several images: the first one is sharp and only for what is close to the camera, each further one is for a larger part. Those that are far away aren't
// drawn in every frame.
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
		// whether it has to be drawn in the next frame; otherwise, it is as it was
		bool is_due = true;
	};

	void construct(vkte::MemoryManager& memory_manager);
	void destruct(vkte::MemoryManager& memory_manager);
	// for the next frame
	void update(const View& view);
	const std::array<Cascade, cascade_count>& get_cascades() const { return cascades; }
	// what is drawn in between goes into the image of the cascade
	void begin(vkte::MemoryManager& memory_manager, vk::CommandBuffer cb, std::size_t cascade) const;
	void end(vkte::MemoryManager& memory_manager, vk::CommandBuffer cb, std::size_t cascade);
	// draws all of them in the next frame, for when everything is different
	void reset() { covered = {}; }

private:
	// what an image shows
	struct Covered
	{
		glm::vec3 center{0.0f};
		float radius = 0.0f;
		glm::vec3 to_sun{0.0f};
		// in frames; without a number, it isn't drawn yet
		std::optional<uint32_t> age;
	};

	std::array<Cascade, cascade_count> cascades;
	std::array<Covered, cascade_count> covered;
};
} // namespace render
