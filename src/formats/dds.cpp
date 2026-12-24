#include "formats/dds.hpp"

#include <algorithm>
#include <format>
#include <utility>

#include "formats/byte_reader.hpp"
#include "formats/error.hpp"

namespace formats
{
namespace
{
constexpr uint32_t magic = 0x20534444;
constexpr uint32_t header_size = 124;
constexpr uint32_t has_code = 4;
constexpr uint32_t dxt1 = 0x31545844;
constexpr uint32_t dxt3 = 0x33545844;
constexpr uint32_t dxt5 = 0x35545844;
constexpr uint32_t max_size = 8192;
} // namespace

NifPixels read_dds(std::span<const std::byte> data)
{
	ByteReader reader(data);
	if (reader.read_u32() != magic || reader.read_u32() != header_size) throw FormatError("This isn't a DDS file");
	reader.read_u32();
	const uint32_t height = reader.read_u32();
	const uint32_t width = reader.read_u32();
	if (width == 0 || height == 0 || width > max_size || height > max_size) throw FormatError(std::format("The picture has a size of {} x {}", width, height));
	// the size of the data, the depth, the count of levels, unused ones, the size of what follows
	reader.read_bytes(15 * sizeof(uint32_t));
	const uint32_t flags = reader.read_u32();
	const uint32_t code = reader.read_u32();
	const uint32_t bits = reader.read_u32();
	const uint32_t red = reader.read_u32();
	// the other masks and what else the picture can do
	reader.read_bytes(8 * sizeof(uint32_t));
	NifPixels pixels;
	const std::size_t block_count = std::size_t((width + 3) / 4) * ((height + 3) / 4);
	std::size_t byte_size = std::size_t(width) * height * 4;
	if ((flags & has_code) != 0)
	{
		if (code != dxt1 && code != dxt3 && code != dxt5) throw FormatError("The picture is packed in another way");
		pixels.format = code == dxt1 ? NifPixels::Format::Bc1 : code == dxt3 ? NifPixels::Format::Bc2 : NifPixels::Format::Bc3;
		byte_size = block_count * (code == dxt1 ? 8 : 16);
	}
	else if (bits != 32) throw FormatError(std::format("The picture has {} bits per pixel", bits));
	const std::span<const std::byte> contents = reader.read_bytes(byte_size);
	pixels.data.assign(contents.begin(), contents.end());
	pixels.levels = {{.width = width, .height = height, .offset = 0, .byte_size = byte_size}};
	// most of them begin with blue
	if ((flags & has_code) == 0 && red == 0x00ff0000)
	{
		for (std::size_t i = 0; i < byte_size; i += 4) std::swap(pixels.data[i], pixels.data[i + 2]);
	}
	return pixels;
}
} // namespace formats
