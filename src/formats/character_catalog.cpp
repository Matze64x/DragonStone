#include "formats/character_catalog.hpp"

#include <algorithm>
#include <format>
#include <unordered_map>
#include <utility>

#include "formats/byte_reader.hpp"
#include "formats/error.hpp"
#include "formats/gamebryo_file.hpp"

namespace formats
{
namespace
{
constexpr std::string_view slot_type = "CSlot";
constexpr std::string_view prototype_type = "CModelPrototype";
constexpr std::string_view template_type = "CModelTemplate";
constexpr uint32_t no_string = 0xffffffff;

std::string get_string(const GamebryoFile& file, uint32_t index)
{
	if (index == no_string) return {};
	if (index >= file.strings.size()) throw FormatError(std::format("The character catalog uses the string {} of {}", index, file.strings.size()));
	return std::string(file.strings[index]);
}

// these end with a zero that counts
std::string read_text(ByteReader& reader)
{
	std::string_view text = reader.read_string();
	if (text.ends_with('\0')) text.remove_suffix(1);
	return std::string(text);
}

void check_end(const ByteReader& reader)
{
	if (reader.get_remaining() > 0) throw FormatError(std::format("{} bytes are left at the end of a block of the character catalog", reader.get_remaining()));
}

CharacterCatalog::Slot read_slot(const GamebryoFile& file, ByteReader reader)
{
	CharacterCatalog::Slot slot;
	slot.name = get_string(file, reader.read_u32());
	slot.bone = get_string(file, reader.read_u32());
	// the hash of the name
	reader.read_u32();
	// the kinds of meshes that fit, then all of those meshes
	reader.read_bytes(std::size_t(reader.read_count(sizeof(uint32_t))) * sizeof(uint32_t));
	reader.read_bytes(std::size_t(reader.read_count(sizeof(uint32_t))) * sizeof(uint32_t));
	check_end(reader);
	return slot;
}

CharacterCatalog::Prototype read_prototype(const GamebryoFile& file, ByteReader reader)
{
	CharacterCatalog::Prototype prototype;
	prototype.name = get_string(file, reader.read_u32());
	// its skeleton, a number that is always 0, its properties
	reader.read_bytes(3 * sizeof(uint32_t));
	// the levels of detail, with the distances they are for
	reader.read_bytes(std::size_t(reader.read_count(3 * sizeof(uint32_t))) * 3 * sizeof(uint32_t));
	// the hashes of the slots in some order, then those with the names
	reader.read_bytes(std::size_t(reader.read_count(sizeof(uint32_t))) * sizeof(uint32_t));
	reader.read_bytes(std::size_t(reader.read_count(2 * sizeof(uint32_t))) * 2 * sizeof(uint32_t));
	// its animations
	reader.read_bytes(std::size_t(reader.read_count(sizeof(uint32_t))) * sizeof(uint32_t));
	const uint32_t slot_count = reader.read_count(2 * sizeof(uint32_t));
	for (uint32_t i = 0; i < slot_count; i++)
	{
		reader.read_u32();
		const uint32_t block = reader.read_u32();
		if (block >= file.blocks.size() || file.blocks[block].type != slot_type) throw FormatError("A prototype has something that isn't a slot");
		prototype.slots.push_back(read_slot(file, ByteReader(file.blocks[block].data)));
	}
	check_end(reader);
	return prototype;
}

bool equals_ignoring_case(std::string_view a, std::string_view b)
{
	const auto to_lower = [](char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; };
	return std::ranges::equal(a, b, {}, to_lower, to_lower);
}
} // namespace

const CharacterCatalog::Template* CharacterCatalog::find_template(std::string_view name) const
{
	const auto found = std::ranges::find_if(templates, [&](const Template& candidate) { return equals_ignoring_case(candidate.name, name); });
	return found == templates.end() ? nullptr : &*found;
}

CharacterCatalog read_character_catalog(std::span<const std::byte> data)
{
	const GamebryoFile file = read_gamebryo_file(data);
	CharacterCatalog catalog;
	std::unordered_map<uint32_t, std::size_t> prototypes;
	for (uint32_t i = 0; i < file.blocks.size(); i++)
	{
		if (file.blocks[i].type != prototype_type) continue;
		prototypes.emplace(i, catalog.prototypes.size());
		catalog.prototypes.push_back(read_prototype(file, ByteReader(file.blocks[i].data)));
	}
	for (const GamebryoFile::Block& block : file.blocks)
	{
		if (block.type != template_type) continue;
		ByteReader reader(block.data);
		CharacterCatalog::Template character;
		character.name = get_string(file, reader.read_u32());
		reader.read_u32();
		const auto prototype = prototypes.find(reader.read_u32());
		if (prototype == prototypes.end()) throw FormatError(std::format("The character \"{}\" has no prototype", character.name));
		character.prototype = prototype->second;
		// its properties
		reader.read_u32();
		character.parts.resize(reader.read_count(2 * sizeof(uint32_t)));
		for (CharacterCatalog::Template::Part& part : character.parts)
		{
			part.slot = read_text(reader);
			part.mesh = read_text(reader);
		}
		// properties again, by name
		catalog.templates.push_back(std::move(character));
	}
	return catalog;
}
} // namespace formats
