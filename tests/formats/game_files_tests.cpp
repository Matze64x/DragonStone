#include <filesystem>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "formats/archive_writer.hpp"
#include "formats/byte_writer.hpp"
#include "formats/damage.hpp"
#include "formats/error.hpp"
#include "formats/game_files.hpp"

namespace
{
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
