#include "formats/texel.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>

namespace formats
{
namespace
{
constexpr uint32_t block_width = 4;

uint64_t read_number(std::span<const std::byte> data, std::size_t offset, std::size_t size)
{
	uint64_t value = 0;
	for (std::size_t i = 0; i < size; i++) value |= uint64_t(data[offset + i]) << (8 * i);
	return value;
}

std::array<float, 3> unpack_color(uint32_t color)
{
	return {float(color >> 11u) / 31.0f, float((color >> 5u) & 63u) / 63.0f, float(color & 31u) / 31.0f};
}

// The colors of a block: two are stored, the others are between them. Only Bc1 may have a transparent one.
std::array<float, 4> read_block_color(std::span<const std::byte> block, uint32_t pixel, bool can_be_transparent)
{
	const uint32_t first = uint32_t(read_number(block, 0, 2));
	const uint32_t second = uint32_t(read_number(block, 2, 2));
	const uint32_t index = uint32_t(read_number(block, 4, 4) >> (2 * pixel)) & 3u;
	const bool has_four = !can_be_transparent || first > second;
	if (!has_four && index == 3) return {0.0f, 0.0f, 0.0f, 0.0f};
	const float part = index == 0 ? 0.0f : index == 1 ? 1.0f : !has_four ? 0.5f : float(index - 1) / 3.0f;
	const std::array<float, 3> from = unpack_color(first);
	const std::array<float, 3> to = unpack_color(second);
	return {std::lerp(from[0], to[0], part), std::lerp(from[1], to[1], part), std::lerp(from[2], to[2], part), 1.0f};
}

float read_block_alpha(std::span<const std::byte> block, uint32_t pixel)
{
	const float first = float(block[0]) / 255.0f;
	const float second = float(block[1]) / 255.0f;
	const uint32_t index = uint32_t(read_number(block, 2, 6) >> (3 * pixel)) & 7u;
	if (index < 2) return index == 0 ? first : second;
	if (first > second) return std::lerp(first, second, float(index - 1) / 7.0f);
	if (index >= 6) return index == 6 ? 0.0f : 1.0f;
	return std::lerp(first, second, float(index - 1) / 5.0f);
}

uint32_t to_pixel(float place, uint32_t size)
{
	return std::min(uint32_t((place - std::floor(place)) * float(size)), size - 1);
}
} // namespace

std::array<float, 4> read_texel(const NifPixels& pixels, float u, float v)
{
	using Format = NifPixels::Format;
	constexpr std::array<float, 4> none{};
	if (pixels.levels.empty() || !std::isfinite(u) || !std::isfinite(v)) return none;
	const NifPixels::Level& level = pixels.levels.front();
	if (level.width == 0 || level.height == 0) return none;
	const std::span<const std::byte> data = pixels.get_level(0, level);
	const uint32_t x = to_pixel(u, level.width);
	const uint32_t y = to_pixel(v, level.height);
	if (pixels.format == Format::Rgb || pixels.format == Format::Rgba)
	{
		const std::size_t channel_count = pixels.format == Format::Rgb ? 3 : 4;
		const std::size_t offset = (std::size_t(y) * level.width + x) * channel_count;
		if (offset + channel_count > data.size()) return none;
		std::array<float, 4> color{0.0f, 0.0f, 0.0f, 1.0f};
		for (std::size_t i = 0; i < channel_count; i++) color[i] = float(data[offset + i]) / 255.0f;
		return color;
	}
	const std::size_t block_size = pixels.format == Format::Bc1 ? 8 : 16;
	const std::size_t offset = (std::size_t(y / block_width) * ((level.width + block_width - 1) / block_width) + x / block_width) * block_size;
	if (offset + block_size > data.size()) return none;
	const std::span<const std::byte> block = data.subspan(offset, block_size);
	const uint32_t pixel = (y % block_width) * block_width + x % block_width;
	if (pixels.format == Format::Bc1) return read_block_color(block, pixel, true);
	std::array<float, 4> color = read_block_color(block.subspan(8), pixel, false);
	color[3] = pixels.format == Format::Bc3 ? read_block_alpha(block, pixel) : float((read_number(block, 0, 8) >> (4 * pixel)) & 15u) / 15.0f;
	return color;
}
} // namespace formats
