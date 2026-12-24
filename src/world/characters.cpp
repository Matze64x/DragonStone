#include "world/characters.hpp"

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
// a child element that only has text
std::string_view get_text(const formats::XmlElement& parent, std::string_view name)
{
	const std::optional<formats::XmlElement> child = parent.find_child(name);
	return child ? child->get_text() : std::string_view();
}

struct Prototype
{
	std::string visual;
	std::string script;
	std::string faction;
	std::string physics;
	std::string inventory;
	float walking_speed = 1.0f;
	float running_speed = 6.0f;
	float sight = 30.0f;
	bool flies = false;
	FlightWeapon flight_weapon;
	CombatValues combat;
	std::string sound_tag;
	std::vector<std::string> sound_banks;
	Character::Effects effects;
};

struct Size
{
	float radius = 0.0f;
	float height = 0.0f;
};

int get_integer(const formats::XmlElement& parent, std::string_view name)
{
	const std::string_view text = get_text(parent, name);
	return text.empty() ? 0 : int(parse_float(text));
}

CombatValues read_combat_values(const formats::XmlElement& source)
{
	CombatValues values{.level = get_integer(source, "DefaultLevel")};
	values.min_melee_damage = get_integer(source, "MinimumMeleeDamage");
	values.max_melee_damage = get_integer(source, "MaximumMeleeDamage");
	values.min_ranged_damage = get_integer(source, "MinimumRangedDamage");
	values.max_ranged_damage = get_integer(source, "MaximumRangedDamage");
	values.min_magic_damage = get_integer(source, "MinimumMagicalDamage");
	values.max_magic_damage = get_integer(source, "MaximumMagicalDamage");
	values.melee_armor = get_integer(source, "MeleeArmorRating");
	values.ranged_armor = get_integer(source, "RangedArmorRating");
	values.magic_armor = get_integer(source, "MagicArmorRating");
	values.range = float(get_integer(source, "Range"));
	values.strikes_standing = get_integer(source, "CanStillMelee") != 0;
	values.strikes_running = get_integer(source, "CanRunMelee") != 0;
	if (!get_text(source, "SlotsOccupation").empty()) values.slots = get_integer(source, "SlotsOccupation");
	values.treasure = get_text(source, "TreasureID");
	return values;
}

FlightWeapon read_flight_weapon(const formats::XmlElement& source)
{
	FlightWeapon weapon;
	const std::optional<formats::XmlElement> parameters = source.find_child("SpecialParameters");
	if (!parameters) return weapon;
	for (const formats::XmlElement parameter : parameters->get_children())
	{
		const std::string_view name = get_attribute(parameter, "Name");
		const float value = parse_float(get_attribute(parameter, "Value"));
		if (name == "NumberOfFireBalls") weapon.count = std::clamp(int(value), 0, 20);
		else if (name == "FireBallShootingFrequency") weapon.interval = std::max(value, 0.01f);
		else if (name == "ShootRange") weapon.range = value;
		else if (name == "FireBallSpeed") weapon.speed = value;
		else if (name == "FireBallLifeTime") weapon.seconds = value;
		else if (name == "FireBallMagicDamage") weapon.damage += value;
		else if (name == "FireBallRangedDamage") weapon.damage += value;
		else if (name == "FireBallDirectionDeviation") weapon.deviation = value;
		else if (name == "CullingRange") weapon.max_distance = value;
		else if (name == "CanTargetGround") weapon.can_target_ground = value != 0.0f;
	}
	return weapon;
}

std::unordered_map<std::string, Prototype> read_prototypes(const formats::GameFiles& files, Episode episode)
{
	std::unordered_map<std::string, Prototype> prototypes;
	const std::optional<formats::XmlDocument> document = read_xml(files, get_episode_directory(episode) + "/rpgstats_characterprototypes.xml");
	const std::optional<formats::XmlElement> list = document ? document->get_root().find_child("Characters") : std::nullopt;
	if (!list) return prototypes;
	for (const formats::XmlElement source : list->get_children())
	{
		Prototype prototype{.visual = std::string(get_text(source, "VisualUUID")), .script = std::string(get_text(source, "DefaultScript")), .faction = std::string(get_text(source, "FactionName")), .physics = std::string(get_text(source, "PhysicsPrototypeName")), .inventory = formats::to_lower(get_text(source, "InventoryPrototype"))};
		prototype.flies = get_text(source, "IsFlying") == "1";
		if (prototype.flies) prototype.flight_weapon = read_flight_weapon(source);
		prototype.combat = read_combat_values(source);
		prototype.sound_tag = get_text(source, "SoundTag");
		const auto get_name = [&](std::string_view name) { return std::string(get_text(source, name)); };
		prototype.effects = {.blood = {get_name("BloodEffectSmall"), get_name("BloodEffectMedium"), get_name("BloodEffectLarge")}, .spark = get_name("HitEffectLarge"), .shot = get_name("RangedTravel"), .shot_impact = get_name("RangedImpact"), .spell = get_name("MagMisTravel"), .spell_impact = get_name("MagMisImpact")};
		if (const std::optional<formats::XmlElement> banks = source.find_child("Soundbanks"))
		{
			for (const formats::XmlElement bank : banks->get_children())
			{
				if (!bank.get_text().empty()) prototype.sound_banks.emplace_back(bank.get_text());
			}
		}
		CombatValues& combat = prototype.combat;
		const std::unordered_map<std::string_view, float*> stat_values{{"WalkingSpeed", &prototype.walking_speed}, {"RunningSpeed", &prototype.running_speed}, {"Sight", &prototype.sight}, {"Vitality", &combat.vitality}, {"Strength", &combat.strength}, {"Dexterity", &combat.dexterity}, {"Intelligence", &combat.intelligence}, {"HPFlatMods", &combat.extra_health}, {"HPPercentileMods", &combat.extra_health_percent}, {"HPRegeneration", &combat.regeneration}, {"CritChance", &combat.critical_chance}};
		if (const std::optional<formats::XmlElement> stats = source.find_child("BaseStats"))
		{
			for (const formats::XmlElement stat : stats->get_children())
			{
				const std::string_view type = stat.find_attribute("Type").value_or("");
				const auto value = stat_values.find(type);
				if (value != stat_values.end()) *value->second = parse_float(get_attribute(stat, "Value"));
				else if (type == "Experience") combat.experience = int(parse_float(get_attribute(stat, "Value")));
			}
		}
		prototypes.try_emplace(std::string(get_attribute(source, "UUID")), std::move(prototype));
	}
	return prototypes;
}

// the files of the models, by the name of the visual
std::unordered_map<std::string, std::string> read_visuals(const formats::GameFiles& files, Episode episode)
{
	std::unordered_map<std::string, std::string> visuals;
	const std::optional<formats::XmlDocument> document = read_xml(files, get_episode_directory(episode) + "/rpgstats_characterprototypes_visual.xml");
	const std::optional<formats::XmlElement> list = document ? document->get_root().find_child("Visuals") : std::nullopt;
	if (!list) return visuals;
	for (const formats::XmlElement visual : list->get_children())
	{
		std::string file = std::format("Win32/Characters/Templates/{}.cat", get_text(visual, "TemplateName"));
		if (files.find(file)) visuals.try_emplace(std::string(get_attribute(visual, "UUID")), std::move(file));
	}
	return visuals;
}

std::unordered_map<std::string, Size> read_sizes(const formats::GameFiles& files, Episode episode)
{
	std::unordered_map<std::string, Size> sizes;
	const std::optional<formats::XmlDocument> document = read_xml(files, get_episode_directory(episode) + "/rpgstats_characterphysicsprototypes.xml");
	const std::optional<formats::XmlElement> list = document ? document->get_root().find_child("CharacterPhysics") : std::nullopt;
	if (!list) return sizes;
	for (const formats::XmlElement physics : list->get_children())
	{
		const float radius = parse_float(get_text(physics, "Radius"));
		// theirs is only that of the part between the round ends
		sizes.try_emplace(std::string(get_attribute(physics, "Name")), Size{.radius = radius, .height = parse_float(get_text(physics, "Height")) + 2.0f * radius});
	}
	return sizes;
}

class Reader
{
public:
	Reader(const formats::GameFiles& files, Episode episode) : prototypes(read_prototypes(files, episode)), visuals(read_visuals(files, episode)), sizes(read_sizes(files, episode)) {}

	// none if it can't be used
	std::optional<Character> read(const formats::XmlElement& source, std::vector<std::string>& problems) const
	{
		const std::optional<formats::XmlElement> rotation = source.find_child("NiMatrix3");
		const std::optional<formats::XmlElement> position = source.find_child("NiPoint3");
		Character character{.name = std::string(get_attribute(source, "UUID")), .prototype = std::string(get_attribute(source, "PrototypeUUID"))};
		const auto prototype = prototypes.find(character.prototype);
		if (prototype == prototypes.end() || !rotation || !position)
		{
			problems.push_back(std::format("The character {} has no prototype or place", character.name));
			return std::nullopt;
		}
		const auto get_own = [&](std::string_view name) { return source.find_attribute(name).value_or(""); };
		character.level_directory = make_level_directory(get_own("RegionName"), get_own("SubRegionName"));
		character.title = get_own("Name");
		character.script = get_own("Script").empty() ? prototype->second.script : std::string(get_own("Script"));
		character.dialog = get_own("Dialog");
		character.lessons = formats::to_lower(get_own("SkillTrainer"));
		copy_prototype(prototype->second, character);
		character.inventory = get_own("InventoryPrototype").empty() ? prototype->second.inventory : formats::to_lower(get_own("InventoryPrototype"));
		character.position = read_vector(*position);
		// they look against the second axis of their models
		character.direction = read_rotation(*rotation) * glm::vec3(0.0f, -1.0f, 0.0f);
		character.is_fixed = get_own("FreezePhysics") == "1";
		if (const std::optional<std::string_view> range = source.find_attribute("CullingRange")) character.max_distance = parse_float(*range);
		// the first one that there is counts
		for (const std::string_view name : {get_own("VisualPrototypeUUIDOverride"), get_own("VisualPrototypeUUID"), std::string_view(prototype->second.visual)})
		{
			const auto visual = visuals.find(std::string(name));
			if (visual == visuals.end()) continue;
			character.model_file = visual->second;
			break;
		}
		if (character.model_file.empty()) problems.push_back(std::format("The character {} has no model ({})", character.name, get_own("VisualPrototypeUUID")));
		return character;
	}

	std::unordered_map<std::string, Character> make_all() const
	{
		std::unordered_map<std::string, Character> characters;
		for (const auto& [name, prototype] : prototypes)
		{
			Character character{.prototype = name, .script = prototype.script, .inventory = prototype.inventory};
			copy_prototype(prototype, character);
			if (const auto visual = visuals.find(prototype.visual); visual != visuals.end()) character.model_file = visual->second;
			characters.try_emplace(formats::to_lower(name), std::move(character));
		}
		return characters;
	}

private:
	// what is the same for all of them
	void copy_prototype(const Prototype& prototype, Character& character) const
	{
		character.faction = prototype.faction;
		character.combat = prototype.combat;
		character.sound_tag = prototype.sound_tag;
		character.sound_banks = prototype.sound_banks;
		character.effects = prototype.effects;
		character.walking_speed = prototype.walking_speed;
		character.running_speed = prototype.running_speed;
		character.sight = prototype.sight;
		character.flies = prototype.flies;
		character.flight_weapon = prototype.flight_weapon;
		if (prototype.flies) character.max_distance = prototype.flight_weapon.max_distance;
		const auto size = sizes.find(prototype.physics);
		if (size == sizes.end()) return;
		character.radius = size->second.radius;
		character.height = size->second.height;
	}

	std::unordered_map<std::string, Prototype> prototypes;
	std::unordered_map<std::string, std::string> visuals;
	std::unordered_map<std::string, Size> sizes;
};
} // namespace

std::vector<Character> load_characters(const formats::GameFiles& files, Episode episode, std::string_view level_directory, std::vector<std::string>& problems)
{
	const Reader reader(files, episode);
	std::vector<Character> characters;
	visit_contents(files, episode, level_directory, "Characters", [&](const formats::XmlElement& source, bool)
	{
		if (std::optional<Character> character = reader.read(source, problems)) characters.push_back(std::move(*character));
	});
	return characters;
}

std::unordered_map<std::string, Character> load_character_prototypes(const formats::GameFiles& files, Episode episode)
{
	return Reader(files, episode).make_all();
}

std::unordered_map<std::string, Character> load_all_characters(const formats::GameFiles& files, Episode episode)
{
	const Reader reader(files, episode);
	std::unordered_map<std::string, Character> characters;
	visit_all_contents(files, episode, "Characters", [&](const formats::XmlElement& source, bool)
	{
		std::vector<std::string> problems;
		if (std::optional<Character> character = reader.read(source, problems)) characters.try_emplace(formats::to_lower(character->name), std::move(*character));
	});
	return characters;
}
} // namespace world
