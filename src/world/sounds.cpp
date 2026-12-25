#include "world/sounds.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <limits>
#include <optional>
#include <string_view>
#include <unordered_map>
#include <utility>

#include "formats/error.hpp"
#include "formats/sound_bank.hpp"
#include "formats/sound_objects.hpp"
#include "formats/text.hpp"
#include "formats/xml_document.hpp"
#include "world/xml_values.hpp"

namespace world
{
namespace
{
constexpr std::string_view regions_file = "soundbanks_win32_regions.xml";
constexpr std::string_view voice_directory = "Sound/Soundbanks/Win32/2009_1/English(US)/";

std::string get_voice_path(std::string_view bank)
{
	return std::format("{}{}.bnk", voice_directory, bank);
}

void add_unique(std::vector<std::string>& names, std::string name)
{
	if (!name.empty() && !std::ranges::contains(names, name)) names.push_back(std::move(name));
}

void add_banks(const formats::XmlElement& parent, std::vector<std::string>& banks)
{
	const std::optional<formats::XmlElement> list = parent.find_child("Soundbanks");
	if (!list) return;
	for (const formats::XmlElement bank : list->get_children())
	{
		// both are in use
		for (const std::string_view attribute : {"FileName", "filename"}) add_unique(banks, formats::to_lower(bank.find_attribute(attribute).value_or("")));
	}
}

// in seconds; 0 if it isn't there
float find_length(const formats::SoundBank& bank, const formats::SoundObjects& objects, std::string_view event)
{
	const auto actions = objects.events.find(formats::get_sound_id(event));
	if (actions == objects.events.end()) return 0.0f;
	for (const uint32_t id : actions->second)
	{
		const auto action = objects.actions.find(id);
		if (action == objects.actions.end() || action->second.kind != formats::SoundAction::Kind::Play) continue;
		auto node = objects.nodes.find(action->second.target);
		// some have several that say the same
		constexpr int max_depth = 8;
		for (int i = 0; i < max_depth && node != objects.nodes.end() && !node->second.entries.empty(); i++) node = objects.nodes.find(node->second.entries.front().node);
		if (node == objects.nodes.end()) continue;
		const auto sound = std::ranges::find(bank.sounds, node->second.sound, &formats::SoundBank::Sound::id);
		if (sound != bank.sounds.end()) return formats::get_sound_seconds(sound->data);
	}
	return 0.0f;
}
} // namespace

LevelSounds load_level_sounds(const formats::GameFiles& files, Episode episode, std::string_view level_directory)
{
	LevelSounds sounds;
	const std::string level = formats::to_lower(level_directory);
	if (const std::optional<formats::XmlDocument> document = read_xml(files, regions_file))
	{
		if (const std::optional<formats::XmlElement> list = document->get_root().find_child("Regions"))
		{
			for (const formats::XmlElement region : list->get_children())
			{
				for (const formats::XmlElement part : region.get_children())
				{
					const std::string_view region_name = region.find_attribute("RegionName").value_or("");
					const std::string_view part_name = part.find_attribute("SubRegionName").value_or("");
					if (formats::to_lower(make_level_directory(region_name, part_name)) != level) continue;
					sounds.event = std::format("MusicRegion_{}_{}", region_name, part_name);
					add_banks(part, sounds.banks);
				}
			}
		}
	}
	// it may be missing in the list
	if (sounds.event.empty())
	{
		std::string name(level_directory);
		std::ranges::replace(name, '/', '_');
		sounds.event = "MusicRegion_" + name;
	}
	visit_xml_files(files, get_episode_directory(episode) + "/Triggers", [&](const formats::XmlDocument& document)
	{
		const std::optional<formats::XmlElement> list = document.get_root().find_child("CRpgStats_V2_TriggerManager");
		if (!list) return;
		for (const formats::XmlElement trigger : list->get_children())
		{
			const std::optional<formats::XmlElement> contents = trigger.find_child("Trigger");
			const std::optional<formats::XmlElement> base = contents ? contents->find_child("Trigger_base") : std::nullopt;
			if (!base || formats::to_lower(make_level_directory(get_attribute(*base, "Region"), base->find_attribute("SubRegion").value_or("Main"))) != level) continue;
			std::string name = formats::to_lower(get_attribute(trigger, "UUID"));
			if (const std::optional<formats::XmlElement> source = contents->find_child("Trigger_PointSound"))
			{
				const std::optional<formats::XmlElement> position = source->find_child("NiPoint3");
				if (position) sounds.points.push_back({.name = std::move(name), .event = std::string(source->find_attribute("SoundEventName").value_or("")), .position = read_vector(*position), .is_active = base->find_attribute("Active").value_or("1") != "0"});
				continue;
			}
			std::optional<Area> area = read_area(*contents);
			if (!area || area->corners.empty()) continue;
			area->level_directory = level_directory;
			if (const std::optional<formats::XmlElement> source = contents->find_child("Trigger_SoundArea"))
			{
				add_banks(*source, sounds.banks);
				sounds.music.push_back({.name = std::move(name), .area = std::move(*area)});
			}
			else if (const std::string_view event = contents->find_attribute("SoundEvent").value_or(""); !event.empty()) sounds.noises.push_back({.name = std::move(name), .event = std::string(event), .area = std::move(*area)});
		}
	});
	return sounds;
}

std::unordered_map<std::string, std::string> load_ground_names(const formats::GameFiles& files)
{
	std::unordered_map<std::string, std::string> names;
	const std::optional<formats::XmlDocument> document = read_xml(files, "rpgstats_soundmaterials.xml");
	const std::optional<formats::XmlElement> list = document ? document->get_root().find_child("Materials") : std::nullopt;
	if (!list) return names;
	for (const formats::XmlElement material : list->get_children())
	{
		const std::optional<formats::XmlElement> patterns = material.find_child("Patterns");
		if (!patterns) continue;
		for (const formats::XmlElement pattern : patterns->get_children()) names.try_emplace(formats::to_lower(pattern.find_attribute("TextureFilename").value_or("")), material.find_attribute("SoundEvent").value_or(""));
	}
	return names;
}

std::string find_ground_name(const std::unordered_map<std::string, std::string>& names, const std::string& texture)
{
	constexpr std::array<std::pair<std::string_view, std::string_view>, 14> words{{{"moss", "GRASS"}, {"grass", "GRASS"}, {"leaves", "GRASS"}, {"pebble", "PEBBLES2"}, {"gravel", "PEBBLES2"}, {"stones", "PEBBLES2"}, {"mud", "MUD"}, {"sand", "SAND"}, {"snow", "SOFT"}, {"lava", "LAVA"}, {"rock", "ROCK"}, {"dirt", "DIRT_DRY"}, {"soil", "DIRT_DRY"}, {"earth", "DIRT_DRY"}}};
	if (const auto name = names.find(texture); name != names.end()) return name->second;
	const auto word = std::ranges::find_if(words, [&](const auto& entry) { return texture.contains(entry.first); });
	return word == words.end() ? std::string() : std::string(word->second);
}

glm::vec3 find_closest(const Area& area, glm::vec3 position)
{
	const float height = std::clamp(position.z, std::min(area.bottom, area.top), std::max(area.bottom, area.top));
	if (area.corners.empty() || area.contains({position.x, position.y, area.bottom})) return {position.x, position.y, height};
	glm::vec2 closest = area.corners.front();
	float distance = std::numeric_limits<float>::max();
	for (std::size_t i = 0; i < area.corners.size(); i++)
	{
		const glm::vec2 start = area.corners[i];
		const glm::vec2 side = area.corners[(i + 1) % area.corners.size()] - start;
		const float part = std::clamp(glm::dot(glm::vec2(position) - start, side) / std::max(glm::dot(side, side), 0.0001f), 0.0f, 1.0f);
		const glm::vec2 candidate = start + side * part;
		const float candidate_distance = glm::distance(candidate, glm::vec2(position));
		if (candidate_distance >= distance) continue;
		distance = candidate_distance;
		closest = candidate;
	}
	return {closest, height};
}

namespace
{
std::vector<std::string> find_voice_names(const Dialog& dialog)
{
	std::vector<std::string> banks;
	for (const Dialog::Line& line : dialog.lines)
	{
		if (line.sound.empty()) continue;
		// the last part is the number of the line
		add_unique(banks, formats::to_lower(line.sound.substr(0, line.sound.rfind('_'))));
	}
	add_unique(banks, formats::to_lower(dialog.name));
	return banks;
}
} // namespace

std::vector<std::string> find_dialog_animation_files(const formats::GameFiles& files, Episode episode, const Dialog& dialog)
{
	std::vector<std::string> found;
	for (const std::string& name : find_voice_names(dialog))
	{
		for (const char* const ending : {"", "English(US)"})
		{
			std::string file = std::format("Win32/Characters/{}/Dialogs/{}{}.dialog", episode == Episode::EgoDraconis ? "Episode_1_Extended" : "Episode_2", name, ending);
			if (files.find(file)) found.push_back(std::move(file));
		}
	}
	return found;
}

std::vector<std::string> find_voice_banks(const formats::GameFiles& files, const Dialog& dialog)
{
	std::vector<std::string> banks = find_voice_names(dialog);
	std::erase_if(banks, [&](const std::string& name) { return !files.find(get_voice_path(name)); });
	return banks;
}

void load_voice_lengths(const formats::GameFiles& files, Dialog& dialog)
{
	for (const std::string& name : find_voice_banks(files, dialog))
	{
		const formats::GameFiles::Entry* const entry = files.find(get_voice_path(name));
		if (!entry) continue;
		try
		{
			const std::vector<std::byte> data = files.read(*entry);
			const formats::SoundBank bank = formats::read_sound_bank(data);
			formats::SoundObjects objects;
			formats::add_sound_objects(bank, objects);
			for (Dialog::Line& line : dialog.lines)
			{
				if (!line.sound.empty() && line.voice_seconds == 0.0f) line.voice_seconds = find_length(bank, objects, line.sound);
			}
		}
		catch (const formats::FormatError&)
		{
			// then the lines are shown as long as others without a voice
		}
	}
}
} // namespace world
