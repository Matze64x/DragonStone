#include "world/hero_looks.hpp"

#include <algorithm>
#include <optional>

#include "formats/xml_document.hpp"
#include "world/xml_values.hpp"

namespace world
{
std::array<HeroLooks, 2> load_hero_looks(const formats::GameFiles& files)
{
	std::array<HeroLooks, 2> looks;
	const std::optional<formats::XmlDocument> document = read_xml(files, "rpgstats_player_customization.xml");
	const std::optional<formats::XmlElement> list = document ? document->get_root().find_child("rpgstats_player_customization") : std::nullopt;
	if (!list) return looks;
	for (const formats::XmlElement type : list->get_children())
	{
		const std::string kind(type.find_attribute("id").value_or(""));
		for (const formats::XmlElement gender : type.get_children())
		{
			HeroLooks& own = looks[gender.find_attribute("id").value_or("") == "Female" ? 1 : 0];
			std::vector<HeroLooks::Choice> choices;
			for (const formats::XmlElement source : gender.get_children()) choices.push_back({.name = std::string(source.find_attribute("name").value_or("")), .title = std::string(source.find_attribute("uilabel").value_or(""))});
			std::ranges::reverse(choices);
			if (kind == "Face") own.faces = std::move(choices);
			else if (kind == "Soundbank")
			{
				std::ranges::sort(choices, {}, &HeroLooks::Choice::name);
				// "Male voice 1: Civilian"
				for (HeroLooks::Choice& choice : choices)
				{
					if (const std::size_t end = choice.title.find(": "); end != std::string::npos) choice.title.erase(0, end + 2);
				}
				own.voices = std::move(choices);
			}
			else if (kind == "Hair")
			{
				for (HeroLooks::Choice& choice : choices)
				{
					// such as "Ponytail Red"
					const std::size_t end = std::min(choice.title.rfind(' '), choice.title.size());
					const std::string style = choice.title.substr(0, end);
					choice.title.erase(0, std::min(end + 1, choice.title.size()));
					auto hair = std::ranges::find(own.hairs, style, &HeroLooks::Hair::title);
					if (hair == own.hairs.end()) hair = own.hairs.insert(own.hairs.end(), {.title = style, .colors = {}});
					hair->colors.push_back(std::move(choice));
				}
			}
		}
	}
	return looks;
}
} // namespace world
