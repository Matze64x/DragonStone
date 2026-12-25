#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>

#include <glm/glm.hpp>

#include "render/view.hpp"
#include "vkte/engine.hpp"

namespace render
{
constexpr std::size_t cascade_count = 4;
constexpr vk::Format shadow_format = vk::Format::eD32Sfloat;

// What the sun sees, in several parts of one image: the first one is sharp and only for what is close to the camera, each further one is for more of the world. What stands still is drawn into an
// image of its own, which lasts until the camera has moved away. In between, only what moves is drawn above it.
class ShadowMap
{
public:
	struct Cascade
	{
		glm::mat4 view_projection{1.0f};
		// up to that distance from the camera, it has everything
		float end = 0.0f;
		// in units of the world
		float texel_size = 0.0f;
		// in the depth of the image
		float bias = 0.0f;
		// whether what stands still has to be drawn in the next frame
		bool is_due = true;
		// far away, shadows of what moves couldn't be seen
		bool has_moving = true;
	};

	void construct(vkte::MemoryManager& memory_manager);
	void destruct(vkte::MemoryManager& memory_manager);
	// For the next frame. The number is another one if what stands still is different.
	void update(const View& view, uint64_t still_version);
	const std::array<Cascade, cascade_count>& get_cascades() const { return cascades; }
	// a part of an image, from -1 to 1 as in clip space; empty if the end isn't after the start
	struct Area
	{
		glm::vec2 start{1.0f};
		glm::vec2 end{-1.0f};

		bool is_empty() const { return end.x <= start.x || end.y <= start.y; }
		void add(const Area& other)
		{
			start = glm::min(start, other.start);
			end = glm::max(end, other.end);
		}
	};
	// one for all of them, two next to each other in each of two rows
	vkte::ImageHandle get_image() const { return image; }
	// What has to be drawn now. The function draws what stands still or what moves in a cascade; the latter is only within the areas.
	void draw(vkte::MemoryManager& memory_manager, vk::CommandBuffer cb, const std::function<void(std::size_t cascade, bool is_still)>& draw_things, const std::array<Area, cascade_count>& moving_areas);
	// draws all of them in the next frame, for when everything is different
	void reset() { covered = {}; }

private:
	// what an image shows
	struct Covered
	{
		glm::vec3 center{0.0f};
		float radius = 0.0f;
		glm::vec3 to_sun{0.0f};
		uint64_t still_version = 0;
		// whether it has been drawn
		bool is_there = false;
		// where there is more in the image than what stands still
		Area moving_area;
	};

	std::array<Cascade, cascade_count> cascades;
	vkte::ImageHandle image;
	// only with what stands still, for those cascades where something may move
	vkte::ImageHandle still_image;
	// whether something has been drawn into them
	bool has_begun = false;
	std::array<Covered, cascade_count> covered;
};
} // namespace render
