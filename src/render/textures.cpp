#include "render/textures.hpp"

#include <algorithm>
#include <bit>
#include <stdexcept>
#include <utility>
#include <vector>

#include "vkte/buffer.hpp"
#include "vkte/image.hpp"

namespace render
{
namespace
{
using Format = formats::NifPixels::Format;

vk::Format to_vk_format(Format format, ColorSpace color_space)
{
	const bool is_srgb = color_space == ColorSpace::Srgb;
	switch (format)
	{
		// three bytes per pixel aren't supported by GPUs, so they get a fourth one
		case Format::Rgb:
		case Format::Rgba: return is_srgb ? vk::Format::eR8G8B8A8Srgb : vk::Format::eR8G8B8A8Unorm;
		case Format::Bc1: return is_srgb ? vk::Format::eBc1RgbaSrgbBlock : vk::Format::eBc1RgbaUnormBlock;
		case Format::Bc2: return is_srgb ? vk::Format::eBc2SrgbBlock : vk::Format::eBc2UnormBlock;
		case Format::Bc3: return is_srgb ? vk::Format::eBc3SrgbBlock : vk::Format::eBc3UnormBlock;
	}
	std::unreachable();
}

void append_with_alpha(std::vector<std::byte>& data, std::span<const std::byte> rgb)
{
	for (std::size_t i = 0; i + 2 < rgb.size(); i += 3)
	{
		data.insert(data.end(), rgb.begin() + std::ptrdiff_t(i), rgb.begin() + std::ptrdiff_t(i + 3));
		data.push_back(std::byte(255));
	}
}

// The GPU has to be idle if the image is used already.
void upload(vkte::Engine& engine, vkte::ImageHandle handle, std::span<const std::byte> data, const std::vector<vk::BufferImageCopy>& regions, const vkte::ImageSubresourceRangeDescription& range, vk::ImageLayout old_layout)
{
	vkte::Storage& storage = engine.get_storage();
	const vkte::ResourceHandle staging_buffer = storage.add_buffer("texture upload", vkte::Buffer::Settings{.byte_size = data.size(), .usage_flags = vk::BufferUsageFlagBits::eTransferSrc, .location = vkte::MemoryLocation::HostVisible, .queues = QueueFamilyFlags::Graphics});
	storage.get_buffer(staging_buffer).update_data_bytes(data.data(), data.size());
	const vk::Image image = engine.get_memory_manager().get_image(handle).get_image();
	engine.get_command().run_one_time_graphics([&](vk::CommandBuffer& cb)
	{
		vkte::perform_image_layout_transition(cb, vkte::ImageTransitionDescription{
			.image = image,
			.range = range,
			.old_layout = old_layout,
			.new_layout = vk::ImageLayout::eTransferDstOptimal,
			.dst_stage = vk::PipelineStageFlagBits2::eCopy,
			.dst_access = vk::AccessFlagBits2::eTransferWrite
		});
		cb.copyBufferToImage(storage.get_buffer(staging_buffer).get(), image, vk::ImageLayout::eTransferDstOptimal, regions);
		vkte::perform_image_layout_transition(cb, vkte::ImageTransitionDescription{
			.image = image,
			.range = range,
			.old_layout = vk::ImageLayout::eTransferDstOptimal,
			.new_layout = vk::ImageLayout::eShaderReadOnlyOptimal,
			.src_stage = vk::PipelineStageFlagBits2::eCopy,
			.src_access = vk::AccessFlagBits2::eTransferWrite,
			.dst_stage = vk::PipelineStageFlagBits2::eFragmentShader,
			.dst_access = vk::AccessFlagBits2::eShaderSampledRead
		});
	});
	storage.destroy(staging_buffer);
}
} // namespace

vkte::ImageHandle add_texture(vkte::Engine& engine, const std::string& name, const model::Texture& texture, ColorSpace color_space)
{
	const formats::NifPixels& pixels = *texture.pixels;
	const formats::NifPixels::Level& first = pixels.levels[0];
	// vkte's images have either one level or all of them, like the game's textures
	const uint32_t full_level_count = uint32_t(std::bit_width(std::max(first.width, first.height)));
	const uint32_t level_count = pixels.levels.size() >= full_level_count ? full_level_count : 1;

	vkte::Image::Settings settings;
	settings.width = first.width;
	settings.height = first.height;
	settings.format = to_vk_format(pixels.format, color_space);
	settings.usage_flags = vk::ImageUsageFlagBits::eSampled | vk::ImageUsageFlagBits::eTransferDst;
	settings.use_mip_maps = level_count > 1;
	settings.queues = QueueFamilyFlags::Graphics;
	settings.sampler.address_mode_u = texture.repeats_u ? vk::SamplerAddressMode::eRepeat : vk::SamplerAddressMode::eClampToEdge;
	settings.sampler.address_mode_v = texture.repeats_v ? vk::SamplerAddressMode::eRepeat : vk::SamplerAddressMode::eClampToEdge;
	settings.layer_count = pixels.face_count;
	if (pixels.face_count == 6) settings.image_view_type = vk::ImageViewType::eCube;
	settings.descriptor_layout = vk::ImageLayout::eShaderReadOnlyOptimal;
	vkte::MemoryManager& memory_manager = engine.get_memory_manager();
	const vkte::ImageHandle handle = memory_manager.add_bindless_image(name, settings);

	// vkte can only upload images whose levels it makes itself, which isn't possible for compressed ones
	std::vector<std::byte> data;
	std::vector<vk::BufferImageCopy> regions;
	for (uint32_t face = 0; face < pixels.face_count; face++)
	{
		for (uint32_t i = 0; i < level_count; i++)
		{
			const formats::NifPixels::Level& level = pixels.levels[i];
			// blocks have to start at a multiple of their size
			constexpr std::size_t max_block_byte_size = 16;
			data.resize((data.size() + max_block_byte_size - 1) / max_block_byte_size * max_block_byte_size);
			regions.emplace_back(data.size(), 0, 0, vk::ImageSubresourceLayers(vk::ImageAspectFlagBits::eColor, i, face, 1), vk::Offset3D(), vk::Extent3D(level.width, level.height, 1));
			const std::span<const std::byte> source = pixels.get_level(face, level);
			if (pixels.format == Format::Rgb) append_with_alpha(data, source);
			else data.insert(data.end(), source.begin(), source.end());
		}
	}
	upload(engine, handle, data, regions, {.level_count = level_count, .layer_count = pixels.face_count}, vk::ImageLayout::eUndefined);
	return handle;
}

void replace_pixels(vkte::Engine& engine, vkte::ImageHandle texture, uint32_t width, uint32_t height, std::span<const std::byte> pixels)
{
	const std::vector<vk::BufferImageCopy> regions{vk::BufferImageCopy(0, 0, 0, vk::ImageSubresourceLayers(vk::ImageAspectFlagBits::eColor, 0, 0, 1), vk::Offset3D(), vk::Extent3D(width, height, 1))};
	upload(engine, texture, pixels, regions, {.level_count = 1, .layer_count = 1}, vk::ImageLayout::eShaderReadOnlyOptimal);
}
} // namespace render
