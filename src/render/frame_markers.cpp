#include "render/frame_markers.hpp"

#include <format>

namespace render
{
void FrameMarkers::construct(vkte::Engine& engine)
{
	vkte::Buffer::Settings settings;
	settings.byte_size = vkte::frames_in_flight * sizeof(Notes);
	settings.usage_flags = vk::BufferUsageFlagBits::eTransferDst;
	settings.location = vkte::MemoryLocation::HostCached;
	settings.queues = QueueFamilyFlags::Graphics;
	buffer = engine.get_storage().add_buffer("frame markers", settings);
	engine.get_storage().get_buffer(buffer).fill_bytes(0, settings.byte_size);
}

void FrameMarkers::destruct(vkte::Engine& engine)
{
	engine.get_storage().destroy(buffer);
}

void FrameMarkers::begin_frame(vkte::Engine& engine)
{
	const Notes notes{};
	newest_frame = engine.get_current_frame();
	engine.get_storage().get_buffer(buffer).update_data_bytes(notes.data(), sizeof(notes), newest_frame * sizeof(Notes));
	current.reset();
}

void FrameMarkers::mark(vkte::Engine& engine, vk::CommandBuffer cb, std::size_t part)
{
	const vk::Buffer notes = engine.get_storage().get_buffer(buffer).get();
	const vk::DeviceSize first = newest_frame * sizeof(Notes);
	if (current) engine.write_marker(cb, vk::PipelineStageFlagBits::eBottomOfPipe, notes, first + (part_count + *current) * sizeof(uint32_t), 1);
	// the last one is only there when everything is finished
	has_notes = engine.write_marker(cb, part + 1 == part_count ? vk::PipelineStageFlagBits::eBottomOfPipe : vk::PipelineStageFlagBits::eTopOfPipe, notes, first + part * sizeof(uint32_t), 1);
	current = part;
}

std::string FrameMarkers::describe(vkte::Engine& engine) const
{
	if (!has_notes) return "";
	std::string text;
	for (uint32_t age = 0; age < vkte::frames_in_flight; age++)
	{
		const uint32_t frame = (newest_frame + vkte::frames_in_flight - age) % vkte::frames_in_flight;
		Notes notes{};
		engine.get_storage().get_buffer(buffer).obtain_data_bytes(notes.data(), sizeof(notes), frame * sizeof(Notes));
		text += age == 0 ? "GPU, latest frame:" : "GPU, frame before:";
		if (notes[part_count - 1] != 0) text += " done";
		else
		{
			bool is_working = false;
			for (std::size_t part = 0; part < part_count; part++)
			{
				if (notes[part] == 0 || notes[part_count + part] != 0) continue;
				text += std::format("{} {}", is_working ? "," : " working on", part_names[part]);
				is_working = true;
			}
			if (!is_working) text += " not started";
		}
		text += '\n';
	}
	return text;
}
} // namespace render
