#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace app
{
// The files with saved games.
class SaveStore
{
public:
	// without a directory, there are none
	explicit SaveStore(std::filesystem::path directory) : directory(std::move(directory)) {}

	bool is_usable() const { return !directory.empty(); }
	// Replaces the last quick save, or the oldest automatic one. Throws a std::runtime_error if it can't be written; the old one stays then.
	void write(std::span<const std::byte> data, bool is_automatic) const;
	// from the newest to the oldest one
	std::vector<std::filesystem::path> find_all() const;

private:
	std::filesystem::path directory;
};

// throws a std::runtime_error if it can't be read
std::vector<std::byte> read_file(const std::filesystem::path& path);
} // namespace app
