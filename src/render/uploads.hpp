#pragma once

#include <cstddef>
#include <memory>
#include <utility>
#include <vector>

#include "formats/nif.hpp"
#include "vkte/engine.hpp"

namespace render
{
// Collects what has to get to the GPU and brings all of it there at once, which is a lot faster than one after the other.
class Uploads
{
public:
	// for a buffer in the memory of the GPU that is as large
	void add(vkte::BufferHandle buffer, std::vector<std::byte> data);
	// For an image with that many levels that nobody has used yet. Afterwards, shaders can read it.
	void add(vkte::ImageHandle image, std::shared_ptr<const formats::NifPixels> pixels, uint32_t level_count);
	std::size_t get_byte_size() const { return byte_size; }
	// has to be called before anything draws with them
	void finish(vkte::Engine& engine);
	// for when all of them are destroyed
	void clear();

private:
	struct Image
	{
		vkte::ImageHandle handle;
		std::shared_ptr<const formats::NifPixels> pixels;
		std::vector<vk::BufferImageCopy> regions;
		uint32_t level_count = 1;
	};
	struct Buffer
	{
		vkte::BufferHandle handle;
		std::vector<std::byte> data;
		std::size_t offset = 0;
	};

	std::vector<Image> images;
	std::vector<Buffer> buffers;
	std::size_t byte_size = 0;

	// returns where it begins
	std::size_t reserve(std::size_t count);
};
} // namespace render
