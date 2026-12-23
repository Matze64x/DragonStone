#include "world/items.hpp"

#include <algorithm>
#include <format>
#include <utility>

#include "formats/xml_document.hpp"
#include "world/xml_values.hpp"

namespace world
{
namespace
{
std::string to_lower(std::string_view text)
{
	std::string lower(text);
	for (char& c : lower)
	{
		if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
		else if (c == '\\') c = '/';
	}
	return lower;
}

std::string get_episode_directory(Episode episode)
{
	return episode == Episode::EgoDraconis ? "Episodes/Episode_1_Extended" : "Episodes/Episode_2";
}

// the region and the part of it, such as "BrokenValley_2" and "Tavern"
struct LevelName
{
	std::string region;
	std::string part;
};

LevelName split_level(std::string_view directory)
{
	constexpr std::string_view start = "World/";
	directory.remove_prefix(std::min(start.size(), directory.size()));
	const std::size_t region_end = std::min(directory.find('/'), directory.size());
	return {.region = std::string(directory.substr(0, region_end)), .part = std::string(directory.substr(directory.rfind('/') + 1))};
}

std::string make_level_directory(std::string_view region, std::string_view part)
{
	return part == "Main" || part.empty() ? std::format("World/{}/Main", region) : std::format("World/{}/Subregions/{}", region, part);
}

// calls the function with every XML file of a directory, but not of those within it
template<class Function>
void visit_files(const formats::GameFiles& files, const std::string& directory, const Function& function)
{
	const std::string start = to_lower(directory) + "/";
	for (const formats::GameFiles::Entry& entry : files.get_entries())
	{
		const std::string name = to_lower(entry.name);
		if (name.starts_with(start) && name.ends_with(".xml") && name.find('/', start.size()) == std::string::npos) function(formats::XmlDocument(files.read(entry)));
	}
}

struct Prototype
{
	std::string type;
	std::string visual;
	std::string title;
};

std::unordered_map<std::string, Prototype> read_prototypes(const formats::GameFiles& files, Episode episode)
{
	std::unordered_map<std::string, Prototype> prototypes;
	const std::optional<formats::XmlDocument> document = read_xml(files, get_episode_directory(episode) + "/rpgstats_itemprototypes.xml");
	if (!document) return prototypes;
	for (const formats::XmlElement group : document->get_root().get_children())
	{
		for (const formats::XmlElement item : group.get_children())
		{
			const std::optional<std::string_view> name = item.find_attribute("UUID");
			if (name) prototypes.try_emplace(std::string(*name), Prototype{.type = std::string(item.find_attribute("ItemType").value_or("")), .visual = std::string(item.find_attribute("VisualUUID").value_or("")), .title = std::string(item.find_attribute("Name").value_or(""))});
		}
	}
	return prototypes;
}

// the files of the models, by the name of the visual
std::unordered_map<std::string, std::string> read_visuals(const formats::GameFiles& files, Episode episode)
{
	std::unordered_map<std::string, std::string> visuals;
	const std::optional<formats::XmlDocument> document = read_xml(files, get_episode_directory(episode) + "/rpgstats_itemvisualprototypes.xml");
	if (!document) return visuals;
	for (const formats::XmlElement group : document->get_root().get_children())
	{
		for (const formats::XmlElement visual : group.get_children())
		{
			const std::optional<std::string_view> name = visual.find_attribute("UUID");
			const std::string folder = to_lower(visual.find_attribute("Folder").value_or(""));
			const std::string file = to_lower(visual.find_attribute("NifFileName").value_or(""));
			if (!name || file.empty()) continue;
			// some have a directory of their own
			for (const std::string& path : {std::format("win32/items/{}/{}.item", folder, file), std::format("win32/items/{}/{}/{}.item", folder, file, file)})
			{
				if (files.find(path)) visuals.try_emplace(std::string(*name), path);
			}
		}
	}
	return visuals;
}
} // namespace

Episode get_episode(std::string_view level_directory)
{
	const std::string region = split_level(level_directory).region;
	return region.starts_with("Exp_") ? Episode::FlamesOfVengeance : Episode::EgoDraconis;
}

std::unordered_map<std::string, Point> load_points(const formats::GameFiles& files, Episode episode)
{
	constexpr std::string_view point_type = "5";
	std::unordered_map<std::string, Point> points;
	visit_files(files, get_episode_directory(episode) + "/Triggers", [&](const formats::XmlDocument& document)
	{
		const std::optional<formats::XmlElement> list = document.get_root().find_child("CRpgStats_V2_TriggerManager");
		if (!list) return;
		for (const formats::XmlElement trigger : list->get_children())
		{
			if (trigger.find_attribute("Type") != point_type) continue;
			const std::optional<formats::XmlElement> contents = trigger.find_child("Trigger");
			const std::optional<formats::XmlElement> orientation = contents ? contents->find_child("Trigger_Orientation") : std::nullopt;
			const std::optional<formats::XmlElement> base = contents ? contents->find_child("Trigger_base") : std::nullopt;
			const std::optional<formats::XmlElement> rotation = orientation ? orientation->find_child("NiMatrix3") : std::nullopt;
			const std::optional<formats::XmlElement> position = orientation ? orientation->find_child("NiPoint3") : std::nullopt;
			if (!base || !rotation || !position) continue;
			// characters look against the second axis
			const glm::vec3 direction = read_rotation(*rotation) * glm::vec3(0.0f, -1.0f, 0.0f);
			points.try_emplace(std::string(get_attribute(trigger, "UUID")), Point{.level_directory = make_level_directory(get_attribute(*base, "Region"), base->find_attribute("SubRegion").value_or("Main")), .position = read_vector(*position), .direction = direction});
		}
	});
	return points;
}

std::vector<Item> load_items(const formats::GameFiles& files, std::string_view level_directory, std::vector<std::string>& problems)
{
	const Episode episode = get_episode(level_directory);
	const LevelName level = split_level(level_directory);
	const std::unordered_map<std::string, Prototype> prototypes = read_prototypes(files, episode);
	const std::unordered_map<std::string, std::string> visuals = read_visuals(files, episode);
	std::vector<Item> items;
	visit_files(files, std::format("{}/Regions/{}/Items", get_episode_directory(episode), level.region), [&](const formats::XmlDocument& document)
	{
		const std::optional<formats::XmlElement> list = document.get_root().find_child("CRpgStats_V2_ItemManager");
		if (!list) return;
		for (const formats::XmlElement source : list->get_children())
		{
			if (source.find_attribute("SubRegionName").value_or("") != level.part) continue;
			const std::optional<formats::XmlElement> rotation = source.find_child("NiMatrix3");
			const std::optional<formats::XmlElement> position = source.find_child("NiPoint3");
			Item item;
			item.name = get_attribute(source, "UUID");
			item.prototype = get_attribute(source, "PrototypeUUID");
			const auto prototype = prototypes.find(item.prototype);
			if (prototype == prototypes.end() || !rotation || !position)
			{
				problems.push_back(std::format("The item {} has no prototype or place", item.name));
				continue;
			}
			item.type = prototype->second.type;
			item.title = source.find_attribute("ItemName").value_or("");
			if (item.title.empty()) item.title = prototype->second.title;
			item.transform = glm::mat4(read_rotation(*rotation));
			item.transform[3] = glm::vec4(read_vector(*position), 1.0f);
			item.is_locked = source.find_attribute("IsLocked").value_or("0") != "0";
			if (item.type == "Door") item.destination = source.find_attribute("TriggerUUID").value_or("");
			const auto visual = visuals.find(prototype->second.visual);
			if (visual != visuals.end()) item.model_file = visual->second;
			else problems.push_back(std::format("The item {} has no model ({})", item.name, prototype->second.visual));
			items.push_back(std::move(item));
		}
	});
	return items;
}
} // namespace world
