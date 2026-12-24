#include "app/save_store.hpp"

#include <algorithm>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace app
{
namespace
{
constexpr const char* ending = ".save";
constexpr int automatic_count = 3;
// a binary PPM image, which other programs can show as well
constexpr const char* picture_ending = ".ppm";
constexpr const char* picture_kind = "P6";
constexpr uint32_t max_picture_size = 4096;

std::filesystem::path get_picture_path(std::filesystem::path path)
{
	return path.replace_extension(picture_ending);
}

// the earliest possible one if there is no such file
std::filesystem::file_time_type get_time(const std::filesystem::path& path)
{
	std::error_code error;
	const std::filesystem::file_time_type time = std::filesystem::last_write_time(path, error);
	return error ? std::filesystem::file_time_type::min() : time;
}
} // namespace

std::filesystem::path SaveStore::get_quick_path() const
{
	return directory / (std::string("quick") + ending);
}

std::filesystem::path SaveStore::find_automatic_path() const
{
	std::vector<std::filesystem::path> paths;
	for (int i = 1; i <= automatic_count; i++) paths.push_back(directory / std::format("auto{}{}", i, ending));
	return *std::ranges::min_element(paths, {}, get_time);
}

std::filesystem::path SaveStore::find_new_path() const
{
	std::error_code error;
	int number = 1;
	while (std::filesystem::exists(directory / std::format("save{}{}", number, ending), error)) number++;
	return directory / std::format("save{}{}", number, ending);
}

void SaveStore::write(const std::filesystem::path& path, std::span<const std::byte> data) const
{
	std::error_code error;
	std::filesystem::create_directories(directory, error);
	std::filesystem::path partial_path = path;
	partial_path += ".part";
	std::ofstream file(partial_path, std::ios::binary);
	file.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
	file.close();
	if (file) std::filesystem::rename(partial_path, path, error);
	if (!file || error) throw std::runtime_error("The game can't be saved to " + path.string());
	// that of the last one doesn't belong to it
	std::filesystem::remove(get_picture_path(path), error);
}

void SaveStore::write_picture(const std::filesystem::path& path, const Picture& picture) const
{
	std::ofstream file(get_picture_path(path), std::ios::binary);
	file << picture_kind << '\n' << picture.width << ' ' << picture.height << "\n255\n";
	file.write(reinterpret_cast<const char*>(picture.pixels.data()), std::streamsize(picture.pixels.size()));
	file.close();
	if (!file) throw std::runtime_error("The picture of " + path.string() + " can't be written");
}

std::optional<SaveStore::Picture> SaveStore::read_picture(const std::filesystem::path& path) const
{
	std::ifstream file(get_picture_path(path), std::ios::binary);
	std::string kind;
	Picture picture;
	int max_value = 0;
	file >> kind >> picture.width >> picture.height >> max_value;
	file.get();
	if (!file || kind != picture_kind || max_value != 255 || picture.width == 0 || picture.height == 0 || picture.width > max_picture_size || picture.height > max_picture_size) return std::nullopt;
	picture.pixels.resize(std::size_t(picture.width) * picture.height * 3);
	file.read(reinterpret_cast<char*>(picture.pixels.data()), std::streamsize(picture.pixels.size()));
	return file ? std::optional(std::move(picture)) : std::nullopt;
}

void SaveStore::remove(const std::filesystem::path& path) const
{
	std::error_code error;
	std::filesystem::remove(path, error);
	if (error) throw std::runtime_error(path.string() + " can't be deleted");
	std::filesystem::remove(get_picture_path(path), error);
}

std::vector<std::filesystem::path> SaveStore::find_all() const
{
	std::vector<std::filesystem::path> paths;
	std::error_code error;
	if (!is_usable()) return paths;
	for (std::filesystem::directory_iterator entry(directory, error); !error && entry != std::filesystem::directory_iterator(); entry.increment(error))
	{
		if (entry->path().extension() == ending) paths.push_back(entry->path());
	}
	std::ranges::sort(paths, std::ranges::greater(), get_time);
	return paths;
}

std::vector<std::byte> read_file(const std::filesystem::path& path)
{
	std::ifstream file(path, std::ios::binary);
	std::vector<char> data{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
	if (!file) throw std::runtime_error(path.string() + " can't be read");
	const std::span<const std::byte> bytes = std::as_bytes(std::span(data));
	return {bytes.begin(), bytes.end()};
}
} // namespace app
