#pragma once

#include <map>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "formats/game_files.hpp"
#include "world/episode.hpp"

namespace world
{
// What the groups of characters think of each other. The case of their names doesn't matter.
class Factions
{
public:
	static constexpr int hostile = 0;
	static constexpr int neutral = 50;
	static constexpr int friendly = 100;

	// whoever belongs to the group belongs to the parent as well
	void add_parent(std::string_view group, std::string_view parent);
	// what the first one thinks of the second one, from hostile to friendly
	void set_attitude(std::string_view first, std::string_view second, int attitude);
	// What is said about the groups themselves counts before what is said about their parents.
	int get_attitude(std::string_view first, std::string_view second) const;
	// whether it is the same or one of its parents
	bool belongs_to(std::string_view group, std::string_view parent) const;

private:
	std::unordered_map<std::string, std::vector<std::string>> parents;
	std::map<std::pair<std::string, std::string>, int> attitudes;

	// the group and all above it, the nearest ones first, with how far they are away
	std::vector<std::pair<std::string, int>> get_line(std::string_view group) const;
};

Factions load_factions(const formats::GameFiles& files, Episode episode);
} // namespace world
