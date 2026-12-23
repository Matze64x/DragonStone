#include "formats/game_files.hpp"

#include <algorithm>
#include <format>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <utility>

#include <libdeflate.h>

#include "formats/byte_reader.hpp"
#include "formats/error.hpp"

namespace formats
{
namespace
{
constexpr std::size_t header_byte_size = 22;
constexpr uint32_t archive_version = 5;
constexpr std::size_t entry_byte_size = 12;
// nothing can be packed better than this with Deflate, so a larger size is damaged
constexpr uint64_t max_pack_ratio = 1032;

std::vector<std::byte> read_file_range(const std::filesystem::path& path, uint64_t offset, uint64_t byte_size)
{
	std::ifstream file(path, std::ios::binary);
	std::vector<std::byte> data(byte_size);
	file.seekg(std::streamoff(offset));
	file.read(reinterpret_cast<char*>(data.data()), std::streamsize(byte_size));
	if (!file) throw std::runtime_error(std::format("Failed to read {} bytes at offset {} of {}", byte_size, offset, path.string()));
	return data;
}

std::string normalize_name(std::string_view name)
{
	std::string normalized(name);
	for (char& c : normalized)
	{
		if (c == '\\') c = '/';
		else if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
	}
	return normalized;
}

std::vector<std::byte> unpack(std::span<const std::byte> packed, uint32_t byte_size)
{
	struct Deleter
	{
		void operator()(libdeflate_decompressor* decompressor) const { libdeflate_free_decompressor(decompressor); }
	};
	const std::unique_ptr<libdeflate_decompressor, Deleter> decompressor(libdeflate_alloc_decompressor());
	if (!decompressor) throw std::bad_alloc();
	std::vector<std::byte> data(byte_size);
	// without a place for the actual size, it has to be exactly this one
	const libdeflate_result result = libdeflate_zlib_decompress(decompressor.get(), packed.data(), packed.size(), data.data(), data.size(), nullptr);
	if (result != LIBDEFLATE_SUCCESS) throw FormatError("The packed data is damaged");
	return data;
}
} // namespace

GameFiles::GameFiles(std::vector<std::filesystem::path> archives) : archives(std::move(archives))
{
	for (std::size_t i = 0; i < this->archives.size(); i++) add_entries(i);
}

void GameFiles::add_entries(std::size_t archive)
{
	const std::filesystem::path& path = archives[archive];
	const auto fail = [&](std::string_view reason) { return FormatError(std::format("{}: {}", path.filename().string(), reason)); };
	const uint64_t file_byte_size = std::filesystem::file_size(path);
	if (file_byte_size < header_byte_size) throw fail("The file is too short for an archive");
	const std::vector<std::byte> header = read_file_range(path, 0, header_byte_size);
	ByteReader header_reader(header);
	if (header_reader.read_u32() != archive_version) throw fail("The file is not an archive of the Developer's Cut");
	// the same in all archives, except for the first of the two flags, which tells how the data is aligned
	header_reader.read_bytes(10);
	const uint64_t data_start = header_reader.read_u32();
	if (data_start < header_byte_size || data_start > file_byte_size) throw fail("The archive's directory reaches past its end");

	// the directory starts within the header
	const std::vector<std::byte> directory = read_file_range(path, header_byte_size - sizeof(uint32_t), data_start - header_byte_size + sizeof(uint32_t));
	ByteReader reader(directory);
	ByteReader name_reader(std::as_bytes(std::span(reader.read_string())));
	const uint32_t count = reader.read_count(entry_byte_size);
	for (uint32_t i = 0; i < count; i++)
	{
		Entry entry{.archive = archive, .name = std::string(name_reader.read_terminated_string())};
		std::ranges::replace(entry.name, '\\', '/');
		entry.offset = data_start + reader.read_u32();
		entry.stored_byte_size = reader.read_u32();
		entry.unpacked_byte_size = reader.read_u32();
		if (entry.offset + entry.stored_byte_size > file_byte_size) throw fail(std::format("The entry \"{}\" reaches past the end", entry.name));
		if (entry.unpacked_byte_size > entry.stored_byte_size * max_pack_ratio) throw fail(std::format("The entry \"{}\" has an invalid size", entry.name));
		if (indices.emplace(normalize_name(entry.name), entries.size()).second) entries.push_back(std::move(entry));
	}
	if (name_reader.get_remaining() > 0) throw fail("The archive has more names than entries");
}

const GameFiles::Entry* GameFiles::find(std::string_view name) const
{
	const auto it = indices.find(normalize_name(name));
	return it == indices.end() ? nullptr : &entries[it->second];
}

std::vector<std::byte> GameFiles::read(const Entry& entry) const
{
	std::vector<std::byte> data = read_file_range(get_archive(entry), entry.offset, entry.stored_byte_size);
	return entry.unpacked_byte_size == 0 ? data : unpack(data, entry.unpacked_byte_size);
}

std::vector<std::filesystem::path> find_archives(const std::filesystem::path& game_directory)
{
	std::vector<std::filesystem::path> archives;
	for (const std::filesystem::directory_entry& file : std::filesystem::recursive_directory_iterator(game_directory / "Data" / "Win32" / "Packed"))
	{
		if (file.is_regular_file() && normalize_name(file.path().extension().string()) == ".dv2") archives.push_back(file.path());
	}
	// the others only repeat each other's files, but the order shouldn't depend on the file system
	const auto get_key = [](const std::filesystem::path& path) { return std::pair(normalize_name(path.filename().string()) != "patch.dv2", path); };
	std::ranges::sort(archives, {}, get_key);
	return archives;
}
} // namespace formats
