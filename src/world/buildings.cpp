#include "world/buildings.hpp"

#include <algorithm>
#include <format>
#include <optional>
#include <unordered_map>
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
	std::string visual;
	std::string faction;
	int experience = 0;
	FlightWeapon weapon;
	std::string shot;
	std::string shot_impact;
	Building building;
};

std::string get_text(const formats::XmlElement& parent, std::string_view name)
{
	const std::optional<formats::XmlElement> child = parent.find_child(name);
	return std::string(child ? child->get_text() : std::string_view());
}

float get_number(const formats::XmlElement& parent, std::string_view name)
{
	const std::string text = get_text(parent, name);
	return text.empty() ? 0.0f : parse_float(text);
}

Prototype read_prototype(const formats::XmlElement& source)
{
	Prototype prototype{.visual = get_text(source, "VisualUUID"), .faction = get_text(source, "FactionName"), .experience = int(get_number(source, "XP")), .shot = get_text(source, "ProjectileVisualTravel"), .shot_impact = get_text(source, "ProjectileVisualImpact")};
	const std::string size = get_text(source, "SizeCategory");
	prototype.building = {.health = std::max(get_number(source, "MaximumHitpoints"), 1.0f), .spawned = formats::to_lower(get_text(source, "SpawnType")), .spawn_interval = std::max(get_number(source, "SpawnInterval"), 1.0f), .max_spawned = int(get_number(source, "SpawnCap")), .influence_range = get_number(source, "InfluenceRange"), .end_look = size == "Large" ? "FF_Destruct_C" : size == "Medium" ? "FF_Destruct_B" : "FF_Destruct_A"};
	for (const formats::XmlElement part : source.get_children())
	{
		const float speed = glm::radians(get_number(part, "RotateSpeed"));
		if (get_number(part, "RotateHorizontal") != 0.0f) prototype.building.turn_speed = speed;
		if (get_number(part, "RotateVertical") == 0.0f) continue;
		prototype.building.pitch_speed = speed;
		prototype.building.min_pitch = glm::radians(get_number(part, "RotateLimitMin"));
		prototype.building.max_pitch = glm::radians(get_number(part, "RotateLimitMax"));
	}
	prototype.building.has_laser = get_text(source, "AttackSkill") == "Laser";
	const float damage = get_number(source, "MagicalDamage") + get_number(source, "RangedDamage");
	const float range = get_number(source, "OptimalRange");
	FlightWeapon& weapon = prototype.weapon;
	weapon.can_target_ground = false;
	if (damage <= 0.0f || range <= 0.0f) return prototype;
	// those of lasers have no speed, as they arrive at once
	constexpr float laser_speed = 300.0f;
	const float speed = get_number(source, "ProjectileSpeed");
	weapon.count = 1;
	weapon.interval = std::max(get_number(source, "AttackInterval"), 0.1f);
	weapon.range = range;
	weapon.speed = speed > 0.0f ? speed : laser_speed;
	weapon.seconds = std::max(get_number(source, "ProjectileLifetime"), 1.0f);
	weapon.damage = damage;
	return prototype;
}

std::unordered_map<std::string, Prototype> read_prototypes(const formats::GameFiles& files, Episode episode)
{
	std::unordered_map<std::string, Prototype> prototypes;
	const std::optional<formats::XmlDocument> document = read_xml(files, get_episode_directory(episode) + "/rpgstats_flyingfortressprototypes.xml");
	const std::optional<formats::XmlElement> list = document ? document->get_root().find_child("Buildings") : std::nullopt;
	if (!list) return prototypes;
	for (const formats::XmlElement source : list->get_children()) prototypes.try_emplace(std::string(get_attribute(source, "UUID")), read_prototype(source));
	return prototypes;
}

// the names of their files
std::unordered_map<std::string, std::string> read_visuals(const formats::GameFiles& files, Episode episode)
{
	std::unordered_map<std::string, std::string> visuals;
	const std::optional<formats::XmlDocument> document = read_xml(files, get_episode_directory(episode) + "/rpgstats_flyingfortressvisualprototypes.xml");
	const std::optional<formats::XmlElement> list = document ? document->get_root().find_child("Visuals") : std::nullopt;
	if (!list) return visuals;
	for (const formats::XmlElement visual : list->get_children()) visuals.try_emplace(std::string(get_attribute(visual, "UUID")), get_text(visual, "KFMFileName"));
	return visuals;
}
} // namespace

Buildings load_buildings(const formats::GameFiles& files, Episode episode, std::string_view level_directory, std::vector<std::string>& problems)
{
	Buildings buildings;
	std::optional<std::unordered_map<std::string, Prototype>> prototypes;
	std::unordered_map<std::string, std::string> visuals;
	visit_contents(files, episode, level_directory, "FlyingFortress", [&](const formats::XmlElement& source, bool belongs_to_story)
	{
		const std::optional<std::string_view> kind = source.find_attribute("PrototypeUUID");
		const std::optional<formats::XmlElement> rotation = source.find_child("NiMatrix3");
		const std::optional<formats::XmlElement> position = source.find_child("NiPoint3");
		if (!kind || !rotation || !position) return;
		if (!prototypes)
		{
			prototypes = read_prototypes(files, episode);
			visuals = read_visuals(files, episode);
		}
		const std::string name(get_attribute(source, "UUID"));
		const auto prototype = prototypes->find(std::string(*kind));
		if (prototype == prototypes->end())
		{
			problems.push_back(std::format("The building {} has no prototype ({})", name, *kind));
			return;
		}
		const Prototype& values = prototype->second;
		// others have the same names in several levels
		const std::string full_name = belongs_to_story ? name : std::format("{}/{}", level_directory, name);
		const std::string id = formats::to_lower(full_name);
		Character character{.name = std::format("{}{}", building_start, full_name), .level_directory = std::string(level_directory), .prototype = std::string(*kind), .faction = values.faction};
		character.combat.experience = values.experience;
		character.effects.shot = values.shot;
		character.effects.shot_impact = values.shot_impact;
		character.position = read_vector(*position);
		const glm::mat3 turn = read_rotation(*rotation);
		// their weapons look along the second axis
		character.direction = turn * glm::vec3(0.0f, 1.0f, 0.0f);
		// only those who fly care about it
		character.flies = true;
		character.is_fixed = true;
		character.flight_weapon = values.weapon;
		character.building = values.building;
		character.sight = values.weapon.range;
		character.max_distance = std::max(values.building.influence_range, character.flight_weapon.max_distance);
		buildings.characters.push_back(std::move(character));

		const auto visual = visuals.find(values.visual);
		const std::string file = visual == visuals.end() ? std::string() : visual->second;
		if (file.empty()) problems.push_back(std::format("The building {} has no model ({})", name, values.visual));
		for (const bool is_ruin : {false, true})
		{
			Item item{.name = name, .id = std::format("{}{}", is_ruin ? ruin_start : building_start, id), .prototype = std::string(*kind), .type = building_type};
			item.transform = glm::mat4(turn);
			item.transform[3] = glm::vec4(read_vector(*position), 1.0f);
			const std::string model = std::format("Win32/FlyingFortresses/{0}/{0}{1}.item", file, is_ruin ? "_Destruct" : "");
			// some leave nothing behind
			if (!file.empty() && (!is_ruin || files.find(model))) item.model_file = model;
			buildings.items.push_back(std::move(item));
		}
	});
	return buildings;
}
} // namespace world
