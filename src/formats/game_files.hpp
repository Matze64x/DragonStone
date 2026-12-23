#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace formats
{
// Everything in the game's archives (see docs/formats/dv2.md) as one directory tree. Reading is const and opens the archive anew, so threads
// can share it.
class GameFiles
{
public:
	struct Entry
	{
		// among the archives
		std::size_t archive = 0;
		// as stored, but with forward slashes
		std::string name;
		// in the archive
		uint64_t offset = 0;
		uint32_t stored_byte_size = 0;
		// 0 if it isn't packed
		uint32_t unpacked_byte_size = 0;
	};

	// If several archives have a file, the first one counts. Throws a FormatError if one isn't valid, a std::runtime_error if it can't
	// be read.
	explicit GameFiles(std::vector<std::filesystem::path> archives);

	std::span<const Entry> get_entries() const { return entries; }
	const std::filesystem::path& get_archive(const Entry& entry) const { return archives.at(entry.archive); }
	// ignores the case of ASCII letters and the kind of slashes, like the game; nullptr if there is none
	const Entry* find(std::string_view name) const;
	// the file's contents, unpacked if necessary
	std::vector<std::byte> read(const Entry& entry) const;

private:
	std::vector<std::filesystem::path> archives;
	std::vector<Entry> entries;
	std::unordered_map<std::string, std::size_t> indices;

	void add_entries(std::size_t archive);
};

// all archives of an installed game in the order for GameFiles: the patch comes before what it replaces
std::vector<std::filesystem::path> find_archives(const std::filesystem::path& game_directory);
} // namespace formats
