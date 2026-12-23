#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <libdeflate.h>

#include "formats/byte_writer.hpp"
#include "formats/damage.hpp"
#include "formats/error.hpp"
#include "formats/game_files.hpp"

namespace
{
struct TestEntry
{
	std::string name;
	std::string contents;
	bool is_packed = false;
};

std::vector<std::byte> pack(std::string_view text)
{
	const std::unique_ptr<libdeflate_compressor, decltype(&libdeflate_free_compressor)> compressor(libdeflate_alloc_compressor(6), &libdeflate_free_compressor);
	std::vector<std::byte> packed(libdeflate_zlib_compress_bound(compressor.get(), text.size()));
	packed.resize(libdeflate_zlib_compress(compressor.get(), text.data(), text.size(), packed.data(), packed.size()));
	return packed;
}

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

class TemporaryDirectory
{
public:
	TemporaryDirectory() : path(std::filesystem::temp_directory_path() / std::format("engine_test_{:08x}{:08x}", std::random_device()(), std::random_device()())) { std::filesystem::create_directory(path); }
	~TemporaryDirectory()
	{
		std::error_code error;
		std::filesystem::remove_all(path, error);
	}
	TemporaryDirectory(const TemporaryDirectory&) = delete;
	TemporaryDirectory& operator=(const TemporaryDirectory&) = delete;

	std::filesystem::path write(const std::filesystem::path& name, std::span<const std::byte> data) const
	{
		const std::filesystem::path file_path = path / name;
		std::filesystem::create_directories(file_path.parent_path());
		std::ofstream file(file_path, std::ios::binary | std::ios::trunc);
		file.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
		return file_path;
	}
	const std::filesystem::path& get_path() const { return path; }

private:
	std::filesystem::path path;
};

const std::vector<TestEntry> test_entries{{"Scripts\\Main.lua", "stored as is"}, {"World\\Terrain.xml", std::string(5000, 'x') + "end", true}};
} // namespace

TEST_CASE("the game's files are read, stored or packed")
{
	const TemporaryDirectory directory;
	const formats::GameFiles files({directory.write("a.dv2", make_archive(test_entries))});
	REQUIRE(files.get_entries().size() == 2);
	CHECK(files.get_entries()[0].name == "Scripts/Main.lua");
	CHECK(files.read(files.get_entries()[0]) == to_bytes("stored as is"));
	CHECK(files.read(files.get_entries()[1]) == to_bytes(test_entries[1].contents));
}

TEST_CASE("the game's files are found regardless of case and slashes")
{
	const TemporaryDirectory directory;
	const formats::GameFiles files({directory.write("a.dv2", make_archive(test_entries))});
	CHECK(files.find("scripts/MAIN.lua") == &files.get_entries()[0]);
	CHECK(files.find("World\\terrain.xml") == &files.get_entries()[1]);
	CHECK(files.find("Terrain.xml") == nullptr);
}

TEST_CASE("the first archive with a file counts")
{
	const TemporaryDirectory directory;
	const std::filesystem::path patch = directory.write("a.dv2", make_archive({{"scripts\\main.lua", "patched"}}));
	const std::filesystem::path original = directory.write("b.dv2", make_archive(test_entries));
	const formats::GameFiles files({patch, original});
	CHECK(files.get_entries().size() == 2);
	const formats::GameFiles::Entry* const entry = files.find("Scripts/Main.lua");
	REQUIRE(entry);
	CHECK(files.read(*entry) == to_bytes("patched"));
	CHECK(files.get_archive(*entry) == patch);
}

TEST_CASE("the patch comes before the other archives")
{
	const TemporaryDirectory directory;
	const std::filesystem::path packed = std::filesystem::path("Data") / "Win32" / "Packed";
	for (const char* const name : {"Characters.dv2", "Patch.dv2", "World/Village/Main/001_XMLs.dv2", "readme.txt"}) directory.write(packed / name, {});
	const std::vector<std::filesystem::path> archives = formats::find_archives(directory.get_path());
	REQUIRE(archives.size() == 3);
	CHECK(archives[0].filename() == "Patch.dv2");
	CHECK(archives[1].filename() == "Characters.dv2");
	CHECK(archives[2].filename() == "001_XMLs.dv2");
}

TEST_CASE("a packed file with the wrong size is rejected")
{
	const TemporaryDirectory directory;
	std::vector<std::byte> archive = make_archive({{"a", "some text", true}});
	// the unpacked size is the last number of the table: 22 bytes of header, "a" with its zero, the count and two numbers come before it
	archive[22 + 2 + 4 + 8] = std::byte(8);
	const formats::GameFiles files({directory.write("a.dv2", archive)});
	CHECK_THROWS_AS(files.read(files.get_entries()[0]), formats::FormatError);
}

TEST_CASE("a missing archive is reported")
{
	CHECK_THROWS_AS(formats::GameFiles({std::filesystem::temp_directory_path() / "engine_no_such_archive"}), std::runtime_error);
}

TEST_CASE("a damaged archive is read or rejected, but nothing else happens")
{
	const TemporaryDirectory directory;
	check_damaged(make_archive({{"Scripts\\Main.lua", "stored as is"}, {"Terrain.xml", std::string(50, 'x') + "end", true}}), [&](std::span<const std::byte> data)
	{
		const formats::GameFiles files({directory.write("a.dv2", data)});
		for (const formats::GameFiles::Entry& entry : files.get_entries()) files.read(entry);
	});
}
