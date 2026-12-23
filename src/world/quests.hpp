#pragma once

#include <string>
#include <unordered_map>
#include <vector>

#include "formats/game_files.hpp"
#include "world/episode.hpp"

namespace world
{
struct Quest
{
	enum class Kind
	{
		Accepted,
		Completed,
		Closed,
		Failed
	};
	// how far it is
	struct Status
	{
		// such as "Completed2": there can be several ways to do it
		std::string name;
		Kind kind = Kind::Accepted;
		std::string summary;
		std::string description;
		// the names of what one gets for it
		std::vector<std::string> rewards;
	};

	std::string name;
	bool is_main = false;
	std::vector<Status> statuses;

	// ignores the case; nullptr if there is none
	const Status* find_status(std::string_view status) const;
};

// all of an episode, by name in lower case
std::unordered_map<std::string, Quest> load_quests(const formats::GameFiles& files, Episode episode);
} // namespace world
