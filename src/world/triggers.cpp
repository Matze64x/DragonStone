#include "world/triggers.hpp"

#include <algorithm>
#include <optional>
#include <utility>

#include "formats/text.hpp"
#include "formats/xml_document.hpp"
#include "world/xml_values.hpp"

namespace world
{
namespace
{
constexpr std::string_view beginning_type = "12";

Area::Kind to_kind(std::string_view type)
{
	if (type == "4") return Area::Kind::Story;
	if (type == "10" || type == "20") return Area::Kind::Damage;
	if (type == "11") return Area::Kind::Repel;
	if (type == "19") return Area::Kind::Checkpoint;
	return Area::Kind::Other;
}

std::optional<Point> read_point(const formats::XmlElement& contents)
{
	for (const std::string_view name : {"Trigger_Orientation", "Trigger_PlayerSpawnPoint", "Trigger_Point"})
	{
		const std::optional<formats::XmlElement> source = contents.find_child(name);
		const std::optional<formats::XmlElement> position = source ? source->find_child("NiPoint3") : std::nullopt;
		if (!position) continue;
		Point point{.position = read_vector(*position)};
		// characters look against the second axis
		if (const std::optional<formats::XmlElement> rotation = source->find_child("NiMatrix3"))
		{
			const glm::mat3 matrix = read_rotation(*rotation);
			point.direction = matrix * glm::vec3(0.0f, -1.0f, 0.0f);
			point.view = matrix * glm::vec3(1.0f, 0.0f, 0.0f);
		}
		return point;
	}
	return std::nullopt;
}
} // namespace

std::optional<Area> read_area(const formats::XmlElement& contents)
{
	const std::optional<formats::XmlElement> source = contents.find_child("Trigger_area");
	const std::optional<formats::XmlElement> polygon = source ? source->find_child("PolyArea") : std::nullopt;
	const std::optional<formats::XmlElement> corners = polygon ? polygon->find_child("Points") : std::nullopt;
	if (!corners) return std::nullopt;
	Area area{.bottom = parse_float(get_attribute(*polygon, "Bottom")), .top = parse_float(get_attribute(*polygon, "Top"))};
	for (const formats::XmlElement corner : corners->get_children())
	{
		if (const std::optional<formats::XmlElement> position = corner.find_child("NiPoint3")) area.corners.push_back(glm::vec2(read_vector(*position)));
	}
	return area;
}

bool Area::contains(glm::vec3 position) const
{
	if (position.z < bottom || position.z > top) return false;
	bool is_inside = false;
	for (std::size_t i = 0, j = corners.size() - 1; i < corners.size(); j = i++)
	{
		const glm::vec2 a = corners[i];
		const glm::vec2 b = corners[j];
		if ((a.y > position.y) != (b.y > position.y) && position.x < (b.x - a.x) * (position.y - a.y) / (b.y - a.y) + a.x) is_inside = !is_inside;
	}
	return is_inside;
}

Triggers load_triggers(const formats::GameFiles& files, Episode episode)
{
	Triggers triggers;
	visit_xml_files(files, get_episode_directory(episode) + "/Triggers", [&](const formats::XmlDocument& document)
	{
		const std::optional<formats::XmlElement> list = document.get_root().find_child("CRpgStats_V2_TriggerManager");
		if (!list) return;
		for (const formats::XmlElement trigger : list->get_children())
		{
			const std::optional<formats::XmlElement> contents = trigger.find_child("Trigger");
			const std::optional<formats::XmlElement> base = contents ? contents->find_child("Trigger_base") : std::nullopt;
			if (!base) continue;
			const std::string name = formats::to_lower(get_attribute(trigger, "UUID"));
			const std::string_view type = get_attribute(trigger, "Type");
			std::string level = make_level_directory(get_attribute(*base, "Region"), base->find_attribute("SubRegion").value_or("Main"));
			constexpr std::string_view dragon_zone_type = "14";
			if (type == dragon_zone_type)
			{
				if (const std::optional<Point> middle = read_point(*contents)) triggers.dragon_zones.try_emplace(name, DragonZone{.level_directory = std::move(level), .position = middle->position, .radius = parse_float(contents->find_attribute("m_fInnerRange").value_or("0"))});
			}
			else if (const std::optional<formats::XmlElement> encounter = contents->find_child("Trigger_PointEncounter"))
			{
				if (const std::optional<formats::XmlElement> position = encounter->find_child("NiPoint3")) triggers.encounter_points.try_emplace(name, EncounterPoint{.level_directory = std::move(level), .position = read_vector(*position), .zone = formats::to_lower(encounter->find_attribute("AreaName").value_or(""))});
			}
			else if (std::optional<Area> area = read_area(*contents))
			{
				area->level_directory = std::move(level);
				area->kind = to_kind(type);
				if (const std::optional<formats::XmlElement> effect = contents->find_child("Trigger_EffectArea"))
				{
					constexpr float min_interval = 0.1f;
					area->damage = std::max(parse_float(effect->find_attribute("DamagePerTick").value_or("0")), 0.0f) / std::max(parse_float(effect->find_attribute("TickInterval").value_or("1")), min_interval);
					area->burn_seconds = std::max(parse_float(effect->find_attribute("ExposureTime").value_or("0")), 0.0f);
				}
				if (const std::optional<formats::XmlElement> trap = contents->find_child("Trigger_TrapArea")) area->trap = formats::to_lower(trap->find_attribute("TrapUUID").value_or(""));
				triggers.areas.try_emplace(name, std::move(*area));
			}
			else if (std::optional<Point> point = read_point(*contents))
			{
				point->level_directory = std::move(level);
				point->is_beginning = type == beginning_type;
				triggers.points.try_emplace(name, std::move(*point));
			}
		}
	});
	return triggers;
}
} // namespace world
