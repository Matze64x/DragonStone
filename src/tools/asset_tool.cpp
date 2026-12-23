#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <mutex>
#include <print>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "formats/game_files.hpp"
#include "formats/gamebryo_file.hpp"
#include "formats/xml_document.hpp"
#include "tools/xml_names.hpp"

namespace
{
constexpr std::string_view usage =
	"Usage: asset_tool <command> <game directory> ...\n"
	"  list <game directory> [text]                 list the files whose names contain <text>, with their unpacked sizes\n"
	"  extract <game directory> <directory> [text]  unpack the files whose names contain <text>\n"
	"  xml <game directory> <name>                  print one of the game's XML files as text\n"
	"  verify <game directory>                      unpack every file and parse the known formats\n";

std::string to_lower(std::string_view text)
{
	std::string lower(text);
	for (char& c : lower)
	{
		if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
	}
	return lower;
}

bool contains_text(const formats::GameFiles::Entry& entry, std::string_view text)
{
	return text.empty() || to_lower(entry.name).contains(to_lower(text));
}

// names come from the archives, so they must not lead out of the target directory
std::filesystem::path to_relative_path(const std::string& name)
{
	const std::filesystem::path path(name);
	const bool leaves_directory = std::ranges::any_of(path, [](const std::filesystem::path& part) { return part == ".."; });
	if (path.empty() || path.has_root_path() || leaves_directory || name.contains(':')) throw std::runtime_error(std::format("Refusing to write the file \"{}\"", name));
	return path;
}

void list(const formats::GameFiles& files, std::string_view text)
{
	for (const formats::GameFiles::Entry& entry : files.get_entries())
	{
		if (contains_text(entry, text)) std::println("{:>10}  {}  ({})", entry.unpacked_byte_size == 0 ? entry.stored_byte_size : entry.unpacked_byte_size, entry.name, files.get_archive(entry).filename().string());
	}
}

void extract(const formats::GameFiles& files, const std::filesystem::path& directory, std::string_view text)
{
	std::size_t count = 0;
	for (const formats::GameFiles::Entry& entry : files.get_entries())
	{
		if (!contains_text(entry, text)) continue;
		const std::filesystem::path path = directory / to_relative_path(entry.name);
		std::filesystem::create_directories(path.parent_path());
		const std::vector<std::byte> data = files.read(entry);
		std::ofstream file(path, std::ios::binary);
		file.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
		file.close();
		if (!file) throw std::runtime_error(std::format("Failed to write {}", path.string()));
		count++;
	}
	std::println("Extracted {} files", count);
}

std::string escape_xml(std::string_view text)
{
	std::string escaped;
	for (const char c : text)
	{
		if (c == '&') escaped += "&amp;";
		else if (c == '<') escaped += "&lt;";
		else if (c == '>') escaped += "&gt;";
		else if (c == '"') escaped += "&quot;";
		else escaped += c;
	}
	return escaped;
}

void print_xml(const formats::XmlElement& element, const tools::XmlNames& names, std::size_t depth)
{
	const std::string name = names.get(element.get_name_hash());
	std::print("{}<{}", std::string(depth, '\t'), name);
	for (std::size_t i = 0; i < element.get_attribute_count(); i++)
	{
		const formats::XmlElement::Attribute attribute = element.get_attribute(i);
		std::print(" {}=\"{}\"", names.get(attribute.name_hash), escape_xml(attribute.value));
	}
	// most of the texts are only what was between the tags to indent them
	const std::string_view text = element.get_text();
	const bool has_text = text.find_first_not_of(" \t\r\n") != std::string_view::npos;
	const formats::XmlElement::Children children = element.get_children();
	const bool has_children = children.begin() != children.end();
	std::print("{}", has_text || has_children ? ">" : "/>");
	if (has_text) std::print("{}", escape_xml(text));
	if (has_children)
	{
		std::println("");
		for (const formats::XmlElement child : children) print_xml(child, names, depth + 1);
		std::print("{}", std::string(depth, '\t'));
	}
	if (has_text || has_children) std::print("</{}>", name);
	std::println("");
}

void print_xml(const formats::GameFiles& files, const std::filesystem::path& game_directory, std::string_view name)
{
	const formats::GameFiles::Entry* const entry = files.find(name);
	if (!entry) throw std::runtime_error(std::format("The game has no file \"{}\"", name));
	const formats::XmlDocument document(files.read(*entry));
	print_xml(document.get_root(), tools::XmlNames(game_directory / "bin" / "Divinity2.exe"), 0);
}

// throws if the data has a known format but isn't valid
void parse(std::string_view name, std::span<const std::byte> data)
{
	// a few XML files, which only the original's navigation needs, are plain text
	if (name.ends_with(".xml") && !name.contains("/ai/")) formats::XmlDocument{data};
	else if (formats::is_gamebryo_file(data)) formats::read_gamebryo_file(data);
}

// returns the number of files that can't be read
std::size_t verify(const formats::GameFiles& files)
{
	const std::span<const formats::GameFiles::Entry> entries = files.get_entries();
	std::atomic<std::size_t> next = 0;
	std::atomic<std::size_t> failure_count = 0;
	std::atomic<uint64_t> byte_size = 0;
	std::mutex output;
	const auto work = [&]
	{
		for (std::size_t i = next++; i < entries.size(); i = next++)
		{
			try
			{
				const std::vector<std::byte> data = files.read(entries[i]);
				byte_size += data.size();
				parse(to_lower(entries[i].name), data);
			}
			catch (const std::exception& e)
			{
				const std::scoped_lock lock(output);
				std::println(stderr, "{}: {}", entries[i].name, e.what());
				failure_count++;
			}
		}
	};
	{
		// leaves something of the computer to others
		std::vector<std::jthread> threads;
		for (unsigned int i = 0; i < std::max(std::thread::hardware_concurrency() / 2, 1u); i++) threads.emplace_back(work);
	}
	std::println("{} files, {} bytes unpacked, {} failures", entries.size(), byte_size.load(), failure_count.load());
	return failure_count;
}

int run(std::span<const char* const> arguments)
{
	const std::string_view command = arguments.empty() ? "" : arguments[0];
	const std::size_t count = arguments.size();
	const bool is_valid = (command == "list" && (count == 2 || count == 3)) || (command == "extract" && (count == 3 || count == 4)) || (command == "xml" && count == 3) || (command == "verify" && count == 2);
	if (!is_valid)
	{
		std::print(stderr, "{}", usage);
		return EXIT_FAILURE;
	}
	const std::filesystem::path game_directory = arguments[1];
	const formats::GameFiles files(formats::find_archives(game_directory));
	if (command == "list") list(files, count == 3 ? arguments[2] : "");
	else if (command == "extract") extract(files, arguments[2], count == 4 ? arguments[3] : "");
	else if (command == "xml") print_xml(files, game_directory, arguments[2]);
	else if (verify(files) > 0) return EXIT_FAILURE;
	return EXIT_SUCCESS;
}
} // namespace

int main(int argc, char** argv)
{
	try
	{
		return run(std::span<const char* const>(argv, std::size_t(argc)).subspan(argc > 0 ? 1 : 0));
	}
	catch (const std::exception& e)
	{
		std::println(stderr, "{}", e.what());
		return EXIT_FAILURE;
	}
}
