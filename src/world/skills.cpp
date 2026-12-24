#include "world/skills.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <utility>

#include "formats/text.hpp"
#include "formats/xml_document.hpp"
#include "world/xml_values.hpp"

namespace world
{
namespace
{
constexpr std::size_t max_parameter_count = 16;
constexpr int max_level_count = 60;

float get_number(const formats::XmlElement& element, std::string_view name)
{
	const std::string_view text = element.find_attribute(name).value_or("");
	// a few are only a space
	return text.find_first_not_of(' ') == std::string_view::npos ? 0.0f : parse_float(text);
}

std::string to_text(float value)
{
	const float rounded = std::round(value * 100.0f) / 100.0f;
	return std::format("{:g}", rounded);
}

// the texts have places for the parameters, such as "[2]"
std::string fill_in(std::string text, const std::vector<float>& parameters)
{
	for (std::size_t i = 0; i < parameters.size(); i++)
	{
		const std::string place = std::format("[{}]", i + 1);
		const std::string value = to_text(parameters[i]);
		for (std::size_t position = text.find(place); position != std::string::npos; position = text.find(place, position + value.size())) text.replace(position, place.size(), value);
	}
	return text;
}

Skill::Level read_level(const formats::XmlElement& source)
{
	Skill::Level level{.description = {}, .cost = int(get_number(source, "EnduranceCost")), .cooldown = get_number(source, "CooldownTime"), .required_level = int(get_number(source, "RequiredLevel")), .parameters = {}};
	if (const std::optional<formats::XmlElement> parameters = source.find_child("Parameters"))
	{
		for (std::size_t i = 1; i <= max_parameter_count; i++)
		{
			const std::string name = std::format("Param{}", i);
			if (!parameters->find_attribute(name)) break;
			level.parameters.push_back(get_number(*parameters, name));
		}
	}
	level.description = fill_in(std::string(source.find_attribute("Description").value_or("")), level.parameters);
	return level;
}

Skill read_skill(const formats::XmlElement& source)
{
	Skill skill{.name = std::string(source.find_attribute("UUID").value_or("")), .flavor = {}, .icon = {}, .levels = {}, .place = {}};
	std::string short_name = skill.name;
	std::erase(short_name, ' ');
	skill.icon = std::format("skillbutton_{}_normal", short_name);
	// they come in any order
	std::vector<std::pair<int, Skill::Level>> levels;
	for (const formats::XmlElement level : source.get_children())
	{
		const int number = int(get_number(level, "Level"));
		if (number < 1 || number > max_level_count) continue;
		levels.emplace_back(number, read_level(level));
		if (skill.flavor.empty()) skill.flavor = std::string(level.find_attribute("LyricalDescription").value_or(""));
	}
	std::ranges::stable_sort(levels, {}, &std::pair<int, Skill::Level>::first);
	for (std::pair<int, Skill::Level>& level : levels)
	{
		// without gaps, so that the number is the index
		if (level.first == int(skill.levels.size()) + 1) skill.levels.push_back(std::move(level.second));
	}
	return skill;
}
} // namespace

const Skill* SkillData::find(std::string_view name) const
{
	const auto skill = skills.find(formats::to_lower(name));
	return skill == skills.end() ? nullptr : &skill->second;
}

SkillData load_skill_data(const formats::GameFiles& files, Episode episode)
{
	SkillData data;
	const std::string directory = get_episode_directory(episode);
	const std::optional<formats::XmlDocument> skills = read_xml(files, directory + "/rpgstats_skillprototypes.xml");
	if (!skills) return data;
	for (const formats::XmlElement list : skills->get_root().get_children())
	{
		for (const formats::XmlElement source : list.get_children())
		{
			Skill skill = read_skill(source);
			std::string key = formats::to_lower(skill.name);
			if (!key.empty() && !skill.levels.empty()) data.skills.try_emplace(std::move(key), std::move(skill));
		}
	}
	const auto visit = [&](const formats::XmlElement& parent, std::string_view attribute, const auto& function)
	{
		for (const formats::XmlElement entry : parent.get_children())
		{
			const auto skill = data.skills.find(formats::to_lower(entry.find_attribute(attribute).value_or("")));
			if (skill != data.skills.end()) function(entry, skill->second);
		}
	};
	if (const std::optional<formats::XmlDocument> tree = read_xml(files, directory + "/rpgstats_skilltree.xml"))
	{
		for (const formats::XmlElement list : tree->get_root().get_children()) visit(list, "SkillUUID", [](const formats::XmlElement& entry, Skill& skill) { skill.place = Skill::Place{.column = int(get_number(entry, "X")), .row = int(get_number(entry, "Y"))}; });
	}
	if (const std::optional<formats::XmlDocument> defaults = read_xml(files, directory + "/DefaultSkills.xml")) visit(defaults->get_root(), "UUID", [](const formats::XmlElement& entry, Skill& skill) { skill.first_level = std::clamp(int(get_number(entry, "Level")), 0, int(skill.levels.size())); });
	return data;
}
} // namespace world
