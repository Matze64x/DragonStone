#include "formats/gamebryo_file.hpp"

#include <format>

#include "formats/byte_reader.hpp"
#include "formats/error.hpp"

namespace formats
{
namespace
{
constexpr std::string_view file_start = "Gamebryo File Format, Version 20.3.0.9\n";
constexpr uint32_t file_version = 0x14030009;
// the highest bit of a type marks blocks of the physics library
constexpr uint16_t type_index_mask = 0x7fff;
} // namespace

bool is_gamebryo_file(std::span<const std::byte> data)
{
	return data.size() >= file_start.size() && ByteReader(data).read_characters(file_start.size()) == file_start;
}

GamebryoFile read_gamebryo_file(std::span<const std::byte> data)
{
	if (!is_gamebryo_file(data)) throw FormatError("The data is not a file of Gamebryo 20.3.0.9");
	ByteReader reader(data);
	reader.read_characters(file_start.size());
	if (reader.read_u32() != file_version) throw FormatError("The file contradicts itself about its version");
	if (reader.read_u8() != 1) throw FormatError("The file is not little-endian");
	// the version of the program that wrote it, which has no influence on the format
	reader.read_u32();
	// each has a type and a size
	const uint32_t block_count = reader.read_count(sizeof(uint16_t) + sizeof(uint32_t));

	std::vector<std::string_view> types(reader.read_u16());
	for (std::string_view& type : types) type = reader.read_string();
	GamebryoFile file;
	file.blocks.resize(block_count);
	for (GamebryoFile::Block& block : file.blocks)
	{
		const std::size_t type = reader.read_u16() & type_index_mask;
		if (type >= types.size()) throw FormatError(std::format("A block has the type {} of {}", type, types.size()));
		block.type = types[type];
	}
	std::vector<uint32_t> byte_sizes(block_count);
	for (uint32_t& byte_size : byte_sizes) byte_size = reader.read_u32();

	const uint32_t string_count = reader.read_u32();
	// the length of the longest one
	reader.read_u32();
	if (string_count > reader.get_remaining() / sizeof(uint32_t)) throw FormatError("The file has more strings than data");
	file.strings.resize(string_count);
	for (std::string_view& string : file.strings) string = reader.read_string();
	const uint32_t group_count = reader.read_count(sizeof(uint32_t));
	reader.read_bytes(std::size_t(group_count) * sizeof(uint32_t));

	for (std::size_t i = 0; i < file.blocks.size(); i++) file.blocks[i].data = reader.read_bytes(byte_sizes[i]);
	file.roots.resize(reader.read_count(sizeof(uint32_t)));
	for (uint32_t& root : file.roots)
	{
		root = reader.read_u32();
		if (root >= block_count) throw FormatError(std::format("The file's root {} doesn't exist", root));
	}
	if (reader.get_remaining() > 0) throw FormatError(std::format("{} bytes are left at the end of the file", reader.get_remaining()));
	return file;
}
} // namespace formats
