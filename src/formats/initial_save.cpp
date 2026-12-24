#include "formats/initial_save.hpp"

#include <algorithm>
#include <memory>
#include <new>
#include <string_view>

#include <libdeflate.h>

#include "formats/byte_reader.hpp"
#include "formats/error.hpp"

namespace formats
{
std::vector<std::byte> unpack_initial_save(std::span<const std::byte> file)
{
	// a few names and numbers come first, then the size of what is packed
	constexpr std::size_t max_header_size = 4096;
	constexpr std::size_t max_size = std::size_t(1) << 26;
	constexpr std::byte zlib_mark{0x78};
	for (std::size_t start = 0; start + sizeof(uint32_t) < file.size() && start < max_header_size; start++)
	{
		ByteReader reader(file.subspan(start));
		const uint32_t size = reader.read_u32();
		if (size != reader.get_remaining() || file[start + sizeof(uint32_t)] != zlib_mark) continue;
		struct Deleter
		{
			void operator()(libdeflate_decompressor* decompressor) const { libdeflate_free_decompressor(decompressor); }
		};
		const std::unique_ptr<libdeflate_decompressor, Deleter> decompressor(libdeflate_alloc_decompressor());
		if (!decompressor) throw std::bad_alloc();
		const std::span<const std::byte> packed = file.subspan(start + sizeof(uint32_t));
		// the size isn't written anywhere
		for (std::size_t limit = std::max<std::size_t>(packed.size() * 8, 4096); limit <= max_size; limit *= 2)
		{
			std::vector<std::byte> contents(limit);
			std::size_t actual_size = 0;
			const libdeflate_result result = libdeflate_zlib_decompress(decompressor.get(), packed.data(), packed.size(), contents.data(), contents.size(), &actual_size);
			if (result == LIBDEFLATE_INSUFFICIENT_SPACE) continue;
			if (result != LIBDEFLATE_SUCCESS) break;
			contents.resize(actual_size);
			return contents;
		}
		throw FormatError("The packed data is damaged");
	}
	throw FormatError("There is nothing packed in the saved game");
}

std::vector<MapMarker> read_map_markers(std::span<const std::byte> contents)
{
	// the parts have no index, but their names stand in front of them
	constexpr std::string_view title = "SaveLoadPreMisc - CGameLogic_MapMarker_Manager";
	constexpr std::size_t min_marker_size = 45;
	const auto found = std::ranges::search(contents, title, {}, {}, [](char letter) { return std::byte(letter); });
	if (found.empty()) throw FormatError("The saved game has no markers");
	ByteReader reader(contents.subspan(std::size_t(found.end() - contents.begin())));
	reader.read_u32();
	std::vector<MapMarker> markers(reader.read_count(min_marker_size));
	for (std::size_t i = 0; i < markers.size(); i++)
	{
		MapMarker& marker = markers[i];
		if (reader.read_u32() != i) throw FormatError("The markers aren't in order");
		reader.read_u32();
		marker.name = reader.read_string();
		marker.region = reader.read_string();
		marker.part = reader.read_string();
		marker.x = reader.read_f32();
		marker.y = reader.read_f32();
		marker.belongs_to_story = reader.read_u8() != 0;
		reader.read_bytes(2);
		marker.is_known = reader.read_u8() != 0;
		reader.read_bytes(1);
		marker.kind = reader.read_string();
		marker.title = reader.read_string();
		reader.read_u32();
	}
	return markers;
}
} // namespace formats
