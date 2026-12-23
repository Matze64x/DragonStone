#pragma once

#include <cstddef>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

struct TestEntry
{
	std::string name;
	std::string contents;
	bool is_packed = false;
};

std::vector<std::byte> make_archive(const std::vector<TestEntry>& entries);

// is deleted at the end with everything in it
class TemporaryDirectory
{
public:
	TemporaryDirectory();
	~TemporaryDirectory();
	TemporaryDirectory(const TemporaryDirectory&) = delete;
	TemporaryDirectory& operator=(const TemporaryDirectory&) = delete;

	// returns the path of the file
	std::filesystem::path write(const std::filesystem::path& name, std::span<const std::byte> data) const;
	const std::filesystem::path& get_path() const { return path; }

private:
	std::filesystem::path path;
};
