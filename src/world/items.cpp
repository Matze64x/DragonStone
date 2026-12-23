#include "world/items.hpp"

#include <format>
#include <utility>

#include "formats/text.hpp"
#include "formats/xml_document.hpp"
#include "world/xml_values.hpp"

namespace world
{
namespace
{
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
			const std::string folder = formats::normalize_path(visual.find_attribute("Folder").value_or(""));
			const std::string file = formats::normalize_path(visual.find_attribute("NifFileName").value_or(""));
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

std::unordered_map<std::string, Point> load_points(const formats::GameFiles& files, Episode episode)
{
	constexpr std::string_view point_type = "5";
	std::unordered_map<std::string, Point> points;
	visit_xml_files(files, get_episode_directory(episode) + "/Triggers", [&](const formats::XmlDocument& document)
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

std::unordered_map<std::string, Path> load_paths(const formats::GameFiles& files, Episode episode)
{
	std::unordered_map<std::string, Path> paths;
	const std::optional<formats::XmlDocument> document = read_xml(files, get_episode_directory(episode) + "/Paths/paths_v2.xml");
	const std::optional<formats::XmlElement> list = document ? document->get_root().find_child("CPathManager") : std::nullopt;
	if (!list) return paths;
	for (const formats::XmlElement source : list->get_children())
	{
		Path path{.level_directory = make_level_directory(get_attribute(source, "Region"), source.find_attribute("SubRegion").value_or("Main"))};
		for (const formats::XmlElement waypoint : source.get_children())
		{
			const std::optional<formats::XmlElement> position = waypoint.find_child("NiPoint3");
			if (position) path.waypoints.push_back({.name = std::string(waypoint.find_attribute("Name").value_or("")), .position = read_vector(*position)});
		}
		paths.try_emplace(std::string(get_attribute(source, "Name")), std::move(path));
	}
	return paths;
}

std::vector<Item> load_items(const formats::GameFiles& files, Episode episode, std::string_view level_directory, std::vector<std::string>& problems)
{
	const std::unordered_map<std::string, Prototype> prototypes = read_prototypes(files, episode);
	const std::unordered_map<std::string, std::string> visuals = read_visuals(files, episode);
	std::vector<Item> items;
	visit_contents(files, episode, level_directory, "Items", [&](const formats::XmlElement& source)
	{
		const std::optional<formats::XmlElement> rotation = source.find_child("NiMatrix3");
		const std::optional<formats::XmlElement> position = source.find_child("NiPoint3");
		Item item;
		item.name = get_attribute(source, "UUID");
		item.prototype = get_attribute(source, "PrototypeUUID");
		const auto prototype = prototypes.find(item.prototype);
		if (prototype == prototypes.end() || !rotation || !position)
		{
			problems.push_back(std::format("The item {} has no prototype or place", item.name));
			return;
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
	});
	return items;
}
} // namespace world
