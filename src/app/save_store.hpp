#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace app
{
// The files with saved games. Each may have a picture of the game next to it.
class SaveStore
{
public:
	// without a directory, there are none
	explicit SaveStore(std::filesystem::path directory) : directory(std::move(directory)) {}

	// of three bytes for red, green and blue
	struct Picture
	{
		uint32_t width = 0;
		uint32_t height = 0;
		std::vector<uint8_t> pixels;
	};

	bool is_usable() const { return !directory.empty(); }
	// where the next one of each kind belongs: the only quick save, the oldest automatic one, or one that isn't there yet
	std::filesystem::path get_quick_path() const;
	std::filesystem::path find_automatic_path() const;
	std::filesystem::path find_new_path() const;
	// Replaces what is there. Throws a std::runtime_error if it can't be written; the old one stays then.
	void write(const std::filesystem::path& path, std::span<const std::byte> data) const;
	// Throws a std::runtime_error if it can't be written.
	void write_picture(const std::filesystem::path& path, const Picture& picture) const;
	// nullopt if there is none, or if it is damaged
	std::optional<Picture> read_picture(const std::filesystem::path& path) const;
	// with its picture; throws a std::runtime_error if that isn't possible
	void remove(const std::filesystem::path& path) const;
	// from the newest to the oldest one
	std::vector<std::filesystem::path> find_all() const;

private:
	std::filesystem::path directory;
};

// throws a std::runtime_error if it can't be read
std::vector<std::byte> read_file(const std::filesystem::path& path);
} // namespace app
