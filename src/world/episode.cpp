#include "world/episode.hpp"

#include <algorithm>
#include <format>
#include <utility>

#include "formats/text.hpp"
#include "world/xml_values.hpp"

namespace world
{
Episode get_episode(std::string_view level_directory)
{
	return split_level(level_directory).region.starts_with("Exp_") ? Episode::FlamesOfVengeance : Episode::EgoDraconis;
}

std::string get_episode_directory(Episode episode)
{
	return episode == Episode::EgoDraconis ? "Episodes/Episode_1_Extended" : "Episodes/Episode_2";
}

LevelName split_level(std::string_view level_directory)
{
	constexpr std::string_view start = "World/";
	level_directory.remove_prefix(std::min(start.size(), level_directory.size()));
	const std::size_t region_end = std::min(level_directory.find('/'), level_directory.size());
	return {.region = std::string(level_directory.substr(0, region_end)), .part = std::string(level_directory.substr(level_directory.rfind('/') + 1))};
}

std::string make_level_directory(std::string_view region, std::string_view part)
{
	return part == "Main" || part.empty() ? std::format("World/{}/Main", region) : std::format("World/{}/Subregions/{}", region, part);
}

void visit_xml_files(const formats::GameFiles& files, std::string_view directory, const std::function<void(const formats::XmlDocument&)>& function)
{
	const std::string start = formats::normalize_path(directory) + "/";
	for (const formats::GameFiles::Entry& entry : files.get_entries())
	{
		const std::string name = formats::normalize_path(entry.name);
		if (name.starts_with(start) && name.ends_with(".xml") && name.find('/', start.size()) == std::string::npos) function(formats::XmlDocument(files.read(entry)));
	}
}

void visit_contents(const formats::GameFiles& files, Episode episode, std::string_view level_directory, std::string_view kind, const std::function<void(const formats::XmlElement&, bool)>& function)
{
	const LevelName level = split_level(level_directory);
	const std::string region = formats::to_lower(level.region);
	const std::string part = formats::to_lower(level.part);
	const std::string directory = get_episode_directory(episode);
	for (const auto& [place, belongs_to_story] : {std::pair(std::format("{}/{}", directory, kind), true), std::pair(std::format("{}/Regions/{}/{}", directory, level.region, kind), false)})
	{
		visit_xml_files(files, place, [&, belongs_to_story](const formats::XmlDocument& document)
		{
			for (const formats::XmlElement list : document.get_root().get_children())
			{
				for (const formats::XmlElement element : list.get_children())
				{
					if (formats::to_lower(element.find_attribute("RegionName").value_or("")) == region && formats::to_lower(element.find_attribute("SubRegionName").value_or("")) == part) function(element, belongs_to_story);
				}
			}
		});
	}
}

void visit_all_contents(const formats::GameFiles& files, Episode episode, std::string_view kind, const std::function<void(const formats::XmlElement&, bool)>& function)
{
	const std::string start = formats::normalize_path(get_episode_directory(episode)) + "/";
	const std::string directory = "/" + formats::to_lower(kind) + "/";
	for (const formats::GameFiles::Entry& entry : files.get_entries())
	{
		const std::string name = formats::normalize_path(entry.name);
		// directly in the episode, or in one of its regions
		const std::string_view rest = std::string_view(name).substr(std::min(start.size() - 1, name.size()));
		const bool belongs_to_story = rest.starts_with(directory);
		if (!name.starts_with(start) || !name.ends_with(".xml") || !(belongs_to_story || (rest.starts_with("/regions/") && rest.contains(directory)))) continue;
		const formats::XmlDocument document(files.read(entry));
		for (const formats::XmlElement list : document.get_root().get_children())
		{
			for (const formats::XmlElement element : list.get_children())
			{
				if (element.find_attribute("RegionName")) function(element, belongs_to_story);
			}
		}
	}
}
} // namespace world
