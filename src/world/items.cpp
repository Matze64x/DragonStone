#include "world/items.hpp"

#include <format>
#include <string_view>
#include <utility>

#include "formats/text.hpp"
#include "formats/xml_document.hpp"
#include "world/item_data.hpp"
#include "world/xml_values.hpp"

namespace world
{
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
		paths.try_emplace(formats::to_lower(get_attribute(source, "Name")), std::move(path));
	}
	return paths;
}

std::vector<Item> load_items(const formats::GameFiles& files, Episode episode, std::string_view level_directory, std::vector<std::string>& problems)
{
	const std::unordered_map<std::string, ItemPrototype> prototypes = load_item_prototypes(files, episode);
	std::vector<Item> items;
	visit_contents(files, episode, level_directory, "Items", [&](const formats::XmlElement& source, bool belongs_to_story)
	{
		const std::optional<formats::XmlElement> rotation = source.find_child("NiMatrix3");
		const std::optional<formats::XmlElement> position = source.find_child("NiPoint3");
		Item item;
		item.name = get_attribute(source, "UUID");
		item.prototype = get_attribute(source, "PrototypeUUID");
		item.belongs_to_story = belongs_to_story;
		item.id = formats::to_lower(belongs_to_story ? item.name : std::format("{}/{}", level_directory, item.name));
		const auto prototype = prototypes.find(formats::to_lower(item.prototype));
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
		item.key = formats::to_lower(source.find_attribute("FunctionParameter").value_or(""));
		item.trap = formats::to_lower(source.find_attribute("TrapUUID").value_or(""));
		item.lock_level = int(parse_float(source.find_attribute("LockpickLevel").value_or("0")));
		item.can_pick_up = prototype->second.can_pick_up;
		item.owner = source.find_attribute("ItemOwnerUUID").value_or("");
		item.can_be_used = prototype->second.can_be_used;
		item.can_walk_through = prototype->second.can_walk_through;
		// its own ones count more than those of its kind
		item.treasure = formats::to_lower(source.find_attribute("TreasurePrototype").value_or(""));
		if (item.treasure.empty()) item.treasure = prototype->second.treasure;
		item.inventory = formats::to_lower(source.find_attribute("InventoryPrototype").value_or(""));
		if (item.inventory.empty()) item.inventory = prototype->second.inventory;
		if (item.type == "Door") item.destination = source.find_attribute("TriggerUUID").value_or("");
		item.model_file = prototype->second.model_file;
		// such as "particles=it_crate_debris physx=it_crate_parts"
		const auto find_part = [&](std::string_view key) -> std::string
		{
			const std::string& parameters = prototype->second.parameters;
			const std::size_t start = parameters.find(key);
			if (item.type != "Container" || start == std::string::npos) return {};
			const std::string name = parameters.substr(start + key.size());
			std::string file = std::format("Win32/Items/IT_Containers/{0}/{0}.item", name.substr(0, name.find(' ')));
			return files.find(file) ? std::move(file) : std::string();
		};
		item.debris_file = find_part("particles=");
		item.pieces_file = find_part("physx=");
		if (item.model_file.empty()) problems.push_back(std::format("The item {} ({}) has no model", item.name, item.prototype));
		items.push_back(std::move(item));
	});
	return items;
}

KnownItems load_known_items(const formats::GameFiles& files, Episode episode)
{
	KnownItems items;
	visit_all_contents(files, episode, "Items", [&](const formats::XmlElement& source, bool belongs_to_story)
	{
		std::string key = formats::to_lower(source.find_attribute("FunctionParameter").value_or(""));
		const std::string title(source.find_attribute("ItemName").value_or(""));
		const std::optional<formats::XmlElement> position = source.find_child("NiPoint3");
		const bool is_entrance = !source.find_attribute("TriggerUUID").value_or("").empty() && !title.empty() && position;
		if (!belongs_to_story && key.empty() && !is_entrance) return;
		const std::string name(get_attribute(source, "UUID"));
		const std::string level = make_level_directory(get_attribute(source, "RegionName"), source.find_attribute("SubRegionName").value_or(""));
		std::string id = formats::to_lower(belongs_to_story ? name : std::format("{}/{}", level, name));
		if (is_entrance) items.entrances.push_back({.door = id, .title = title, .level_directory = level, .position = read_vector(*position)});
		if (belongs_to_story || !key.empty()) items.kinds.try_emplace(std::move(id), ItemKind{.prototype = formats::to_lower(get_attribute(source, "PrototypeUUID")), .key = std::move(key)});
	});
	return items;
}
} // namespace world
