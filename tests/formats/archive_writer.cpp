#include "formats/archive_writer.hpp"

#include <format>
#include <fstream>
#include <memory>
#include <random>
#include <string_view>
#include <system_error>

#include <libdeflate.h>

#include "formats/byte_writer.hpp"

namespace
{
std::vector<std::byte> pack(std::string_view text)
{
	const std::unique_ptr<libdeflate_compressor, decltype(&libdeflate_free_compressor)> compressor(libdeflate_alloc_compressor(6), &libdeflate_free_compressor);
	std::vector<std::byte> packed(libdeflate_zlib_compress_bound(compressor.get(), text.size()));
	packed.resize(libdeflate_zlib_compress(compressor.get(), text.data(), text.size(), packed.data(), packed.size()));
	return packed;
}
} // namespace

std::vector<std::byte> make_archive(const std::vector<TestEntry>& entries)
{
	std::vector<std::byte> names;
	std::vector<std::byte> table;
	std::vector<std::byte> contents;
	for (const TestEntry& entry : entries)
	{
		append_text(names, entry.name);
		names.push_back(std::byte(0));
		const std::vector<std::byte> stored = entry.is_packed ? pack(entry.contents) : to_bytes(entry.contents);
		append_u32(table, contents.size());
		append_u32(table, stored.size());
		append_u32(table, entry.is_packed ? entry.contents.size() : 0);
		append(contents, stored);
	}
	std::vector<std::byte> archive;
	append_u32(archive, 5);
	append_u32(archive, 1);
	append_u32(archive, 4);
	append_u8(archive, 1);
	append_u8(archive, 1);
	append_u32(archive, 22 + names.size() + 4 + table.size());
	append_u32(archive, names.size());
	append(archive, names);
	append_u32(archive, entries.size());
	append(archive, table);
	append(archive, contents);
	return archive;
}

TemporaryDirectory::TemporaryDirectory() : path(std::filesystem::temp_directory_path() / std::format("engine_test_{:08x}{:08x}", std::random_device()(), std::random_device()()))
{
	std::filesystem::create_directory(path);
}

TemporaryDirectory::~TemporaryDirectory()
{
	std::error_code error;
	std::filesystem::remove_all(path, error);
}

std::filesystem::path TemporaryDirectory::write(const std::filesystem::path& name, std::span<const std::byte> data) const
{
	const std::filesystem::path file_path = path / name;
	std::filesystem::create_directories(file_path.parent_path());
	std::ofstream file(file_path, std::ios::binary | std::ios::trunc);
	file.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
	return file_path;
}
