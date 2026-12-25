#include "render/uploads.hpp"

#include <cstring>
#include <span>

#include "parallel/for_each.hpp"
#include "profile/profile.hpp"
#include "vkte/buffer.hpp"
#include "vkte/image.hpp"

namespace render
{
namespace
{
using Format = formats::NifPixels::Format;

// three bytes per pixel aren't supported by GPUs, so they get a fourth one
std::size_t get_gpu_byte_size(const formats::NifPixels& pixels, const formats::NifPixels::Level& level)
{
	const std::size_t count = pixels.get_level(0, level).size();
	return pixels.format == Format::Rgb ? count / 3 * 4 : count;
}

void copy_level(std::byte* target, const formats::NifPixels& pixels, uint32_t face, const formats::NifPixels::Level& level)
{
	const std::span<const std::byte> source = pixels.get_level(face, level);
	if (pixels.format != Format::Rgb)
	{
		std::memcpy(target, source.data(), source.size());
		return;
	}
	for (std::size_t i = 0; i + 2 < source.size(); i += 3)
	{
		const std::byte pixel[4]{source[i], source[i + 1], source[i + 2], std::byte(255)};
		std::memcpy(target + i / 3 * 4, pixel, sizeof(pixel));
	}
}
} // namespace

std::size_t Uploads::reserve(std::size_t count)
{
	// blocks of compressed pictures have to start at a multiple of their size
	constexpr std::size_t alignment = 16;
	const std::size_t start = (byte_size + alignment - 1) / alignment * alignment;
	byte_size = start + count;
	return start;
}

void Uploads::add(vkte::BufferHandle buffer, std::vector<std::byte> data)
{
	const std::size_t offset = reserve(data.size());
	buffers.push_back({.handle = buffer, .data = std::move(data), .offset = offset});
}

void Uploads::add(vkte::ImageHandle image, std::shared_ptr<const formats::NifPixels> pixels, uint32_t level_count)
{
	Image& next = images.emplace_back(Image{.handle = image, .pixels = std::move(pixels), .regions = {}, .level_count = level_count});
	for (uint32_t face = 0; face < next.pixels->face_count; face++)
	{
		for (uint32_t i = 0; i < level_count; i++)
		{
			const formats::NifPixels::Level& level = next.pixels->levels[i];
			next.regions.emplace_back(reserve(get_gpu_byte_size(*next.pixels, level)), 0, 0, vk::ImageSubresourceLayers(vk::ImageAspectFlagBits::eColor, i, face, 1), vk::Offset3D(), vk::Extent3D(level.width, level.height, 1));
		}
	}
}

void Uploads::clear()
{
	images.clear();
	buffers.clear();
	byte_size = 0;
}

void Uploads::finish(vkte::Engine& engine)
{
	if (byte_size == 0) return clear();
	const profile::Scope scope("load: uploads");
	vkte::Storage& storage = engine.get_storage();
	vkte::MemoryManager& memory_manager = engine.get_memory_manager();
	const vkte::ResourceHandle staging_buffer = storage.add_buffer("uploads", vkte::Buffer::Settings{.byte_size = byte_size, .usage_flags = vk::BufferUsageFlagBits::eTransferSrc, .location = vkte::MemoryLocation::HostVisible, .queues = QueueFamilyFlags::Graphics});
	const std::span<std::byte> staging = storage.get_buffer(staging_buffer).get_mapped_data<std::byte>();
	parallel::for_each(images.size(), [&](std::size_t i)
	{
		const Image& image = images[i];
		for (const vk::BufferImageCopy& region : image.regions) copy_level(staging.data() + region.bufferOffset, *image.pixels, region.imageSubresource.baseArrayLayer, image.pixels->levels[region.imageSubresource.mipLevel]);
	});
	parallel::for_each(buffers.size(), [&](std::size_t i) { std::memcpy(staging.data() + buffers[i].offset, buffers[i].data.data(), buffers[i].data.size()); });
	engine.get_command().run_one_time_graphics([&](vk::CommandBuffer& cb)
	{
		const vk::Buffer source = storage.get_buffer(staging_buffer).get();
		for (const Buffer& buffer : buffers) cb.copyBuffer(source, memory_manager.get_buffer(buffer.handle).get(), vk::BufferCopy(buffer.offset, 0, buffer.data.size()));
		const auto transition = [&](const Image& image, bool is_before)
		{
			vkte::ImageTransitionDescription description{.image = memory_manager.get_image(image.handle).get_image(), .range = {.level_count = image.level_count, .layer_count = image.pixels->face_count}};
			if (is_before)
			{
				description.old_layout = vk::ImageLayout::eUndefined;
				description.new_layout = vk::ImageLayout::eTransferDstOptimal;
				description.dst_stage = vk::PipelineStageFlagBits2::eCopy;
				description.dst_access = vk::AccessFlagBits2::eTransferWrite;
			}
			else
			{
				description.old_layout = vk::ImageLayout::eTransferDstOptimal;
				description.new_layout = vk::ImageLayout::eShaderReadOnlyOptimal;
				description.src_stage = vk::PipelineStageFlagBits2::eCopy;
				description.src_access = vk::AccessFlagBits2::eTransferWrite;
				description.dst_stage = vk::PipelineStageFlagBits2::eFragmentShader;
				description.dst_access = vk::AccessFlagBits2::eShaderSampledRead;
			}
			vkte::perform_image_layout_transition(cb, description);
		};
		for (const Image& image : images)
		{
			transition(image, true);
			cb.copyBufferToImage(source, memory_manager.get_image(image.handle).get_image(), vk::ImageLayout::eTransferDstOptimal, image.regions);
			transition(image, false);
		}
		const vk::MemoryBarrier2 barrier(vk::PipelineStageFlagBits2::eCopy, vk::AccessFlagBits2::eTransferWrite, vk::PipelineStageFlagBits2::eVertexShader | vk::PipelineStageFlagBits2::eFragmentShader | vk::PipelineStageFlagBits2::eIndexInput, vk::AccessFlagBits2::eShaderRead | vk::AccessFlagBits2::eIndexRead);
		cb.pipelineBarrier2(vk::DependencyInfo({}, barrier, {}, {}));
	});
	storage.destroy(staging_buffer);
	clear();
}
} // namespace render
