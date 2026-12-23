#pragma once

#include <functional>
#include <string>
#include <string_view>

#include "formats/game_files.hpp"
#include "formats/xml_document.hpp"

namespace world
{
// The two games, whose data are apart from each other. The levels aren't: both use the Battle Tower, but not with the same things in it.
enum class Episode
{
	EgoDraconis,
	FlamesOfVengeance
};

// the one that a level belongs to, or the first one if it belongs to both
Episode get_episode(std::string_view level_directory);
// where its data is
std::string get_episode_directory(Episode episode);

// a level as the episode's data call it, such as "BrokenValley_2" and "Tavern"
struct LevelName
{
	std::string region;
	// "Main" if it isn't only a part of the region
	std::string part;
};

LevelName split_level(std::string_view level_directory);
std::string make_level_directory(std::string_view region, std::string_view part);

// calls the function with every XML file of a directory, but not of those within it
void visit_xml_files(const formats::GameFiles& files, std::string_view directory, const std::function<void(const formats::XmlDocument&)>& function);
// Calls the function with everything of a kind ("Items" or "Characters") in all levels, and whether it belongs to the story.
void visit_all_contents(const formats::GameFiles& files, Episode episode, std::string_view kind, const std::function<void(const formats::XmlElement&, bool)>& function);
// Calls the function with everything of a kind ("Items" or "Characters") that is in a level. It is in two places: what belongs to the story, for which the
// function also gets true, is apart from the rest.
void visit_contents(const formats::GameFiles& files, Episode episode, std::string_view level_directory, std::string_view kind, const std::function<void(const formats::XmlElement&, bool)>& function);
} // namespace world
