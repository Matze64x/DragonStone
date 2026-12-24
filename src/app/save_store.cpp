#include "app/save_store.hpp"

#include <algorithm>
#include <format>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace app
{
namespace
{
constexpr const char* ending = ".save";
constexpr int automatic_count = 3;

// the earliest possible one if there is no such file
std::filesystem::file_time_type get_time(const std::filesystem::path& path)
{
	std::error_code error;
	const std::filesystem::file_time_type time = std::filesystem::last_write_time(path, error);
	return error ? std::filesystem::file_time_type::min() : time;
}
} // namespace

void SaveStore::write(std::span<const std::byte> data, bool is_automatic) const
{
	std::filesystem::path path = directory / (std::string("quick") + ending);
	if (is_automatic)
	{
		std::vector<std::filesystem::path> paths;
		for (int i = 1; i <= automatic_count; i++) paths.push_back(directory / std::format("auto{}{}", i, ending));
		path = *std::ranges::min_element(paths, {}, get_time);
	}
	std::error_code error;
	std::filesystem::create_directories(directory, error);
	std::filesystem::path partial_path = path;
	partial_path += ".part";
	std::ofstream file(partial_path, std::ios::binary);
	file.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
	file.close();
	if (file) std::filesystem::rename(partial_path, path, error);
	if (!file || error) throw std::runtime_error("The game can't be saved to " + path.string());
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
