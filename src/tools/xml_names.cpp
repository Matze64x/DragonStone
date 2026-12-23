#include "tools/xml_names.hpp"

#include <array>
#include <format>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string_view>

#include "formats/xml_document.hpp"

namespace tools
{
namespace
{
// Names that aren't in the program, found by trying which words have the hashes. The short ones are the most plausible of several.
constexpr std::array<std::string_view, 80> guessed_names{
	"AnimationState", "AnimationTrack", "AnimationTracks", "Areas", "AutoDestroy", "Cast", "Crystals", "Cue", "CustomAnimations", "DefaultSkills", "EffectType", "EncounterName", "ExtraData1", "ExtraData2", "First", "Flag", "Focus", "FontFile", "Freq", "Functions",
	"HPMod", "Hints", "InvertY", "IsGenerated", "Layer", "Level", "Links", "Male", "Page", "PhysicsNode", "Quest", "Reward", "Rules", "Shot", "SkillType", "Slots", "SpecialParameter", "Stat", "StatType", "Sun", "TableList", "TextureOverride", "UUIDCounter", "XP", "XRef",
	"cat", "clipf", "clipn", "dialogprice", "dofe", "doff", "dofp", "doft", "explosions", "fov", "itemtype", "m_ID", "modifiers", "npc", "presets", "prototypeslot", "regions", "room", "sName", "scale", "skillentry", "skills", "sky", "smd", "statentry", "statrequirement", "swoosh", "uid", "yaw",
	"key0", "key5", "key6", "key7", "key8", "key9"
};
constexpr int max_parameter = 13;

bool is_name_character(char c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}
} // namespace

XmlNames::XmlNames(const std::filesystem::path& program)
{
	const auto add = [&](std::string_view name) { names.try_emplace(formats::hash_xml_name(name), name); };
	for (const std::string_view name : guessed_names) add(name);
	for (int i = 1; i <= max_parameter; i++) add(std::format("Param{}", i));

	std::ifstream file(program, std::ios::binary);
	const std::string data{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
	if (data.empty()) throw std::runtime_error(std::format("Failed to read {}", program.string()));
	// strings in the program end with a zero; what looks like one within its code does no harm
	constexpr std::size_t max_length = 64;
	std::size_t start = 0;
	for (std::size_t i = 0; i < data.size(); i++)
	{
		if (is_name_character(data[i])) continue;
		if (data[i] == '\0' && i > start && i - start <= max_length) add(std::string_view(data).substr(start, i - start));
		start = i + 1;
	}
}

std::string XmlNames::get(uint32_t hash) const
{
	const auto name = names.find(hash);
	return name == names.end() ? std::format("unknown_{:08x}", hash) : name->second;
}
} // namespace tools
