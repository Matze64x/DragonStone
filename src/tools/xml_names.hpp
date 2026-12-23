#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>

namespace tools
{
// Finds the names whose hashes are in the game's XML files. Only for people who look at the files; the engine asks for names it knows.
class XmlNames
{
public:
	// most of the names are in the game's program
	explicit XmlNames(const std::filesystem::path& program);

	// the hash as a number if the name is unknown
	std::string get(uint32_t hash) const;

private:
	std::unordered_map<uint32_t, std::string> names;
};
} // namespace tools
