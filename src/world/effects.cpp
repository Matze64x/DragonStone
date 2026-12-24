#include "world/effects.hpp"

#include <optional>

#include "formats/text.hpp"
#include "formats/xml_document.hpp"

namespace world
{
const EffectData::Kind* EffectData::find(std::string_view name) const
{
	const auto kind = kinds.find(formats::to_lower(name));
	return kind == kinds.end() ? nullptr : &kind->second;
}

EffectData load_effect_data(const formats::GameFiles& files)
{
	EffectData data;
	const formats::GameFiles::Entry* const entry = files.find("rpgstats_effectprototypes.xml");
	if (!entry) return data;
	const formats::XmlDocument document(files.read(*entry));
	for (const formats::XmlElement group : document.get_root().get_children())
	{
		for (const formats::XmlElement effect : group.get_children())
		{
			// the animations are in the file of the model as well
			std::string file = formats::normalize_path(effect.find_attribute("KFMFileName").value_or(""));
			file = "win32/effects/" + file.substr(0, file.rfind('.')) + ".item";
			// some were never made
			if (files.find(file)) data.kinds.emplace(formats::to_lower(effect.find_attribute("Name").value_or("")), EffectData::Kind{.model_file = file, .is_lasting = effect.find_attribute("AutoDestroy") == "0"});
		}
	}
	return data;
}
} // namespace world
