#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

#include "vkte/engine.hpp"

namespace render
{
// The GPU notes how far it has got with a frame in a buffer that can still be read after the driver has given up on it. Only some GPUs can do that.
class FrameMarkers
{
public:
	// Parts of a frame, which are drawn in this order and have the numbers from 0 on. The last one is only its end.
	static constexpr std::array<const char*, 7> part_names{"shadows", "depth", "occlusion", "solid", "water and transparent", "window", "end"};
	static constexpr std::size_t part_count = part_names.size();

	void construct(vkte::Engine& engine);
	void destruct(vkte::Engine& engine);
	// when the GPU doesn't use the frame's notes anymore
	void begin_frame(vkte::Engine& engine);
	// at the start of a part, which ends the one before
	void mark(vkte::Engine& engine, vk::CommandBuffer cb, std::size_t part);
	// for each frame that the GPU may have worked on, with a line for each; empty if it can't note anything
	std::string describe(vkte::Engine& engine) const;

private:
	// whether each part has been started, and then whether it has been finished
	using Notes = std::array<uint32_t, 2 * part_count>;

	vkte::ResourceHandle buffer;
	// whose notes are the newest ones
	uint32_t newest_frame = 0;
	std::optional<std::size_t> current;
	bool has_notes = false;
};
} // namespace render
