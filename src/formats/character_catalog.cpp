#include "formats/character_catalog.hpp"

#include <algorithm>
#include <format>
#include <unordered_map>
#include <utility>

#include "formats/byte_reader.hpp"
#include "formats/error.hpp"
#include "formats/gamebryo_file.hpp"
#include "formats/text.hpp"

namespace formats
{
namespace
{
constexpr std::string_view slot_type = "CSlot";
constexpr std::string_view mesh_type = "CMesh";
constexpr std::string_view entry_type = "CMeshEntry";
constexpr std::string_view prototype_type = "CModelPrototype";
constexpr std::string_view template_type = "CModelTemplate";
constexpr std::string_view property_type = "CPropertyGroup";
constexpr std::string_view animation_type = "CKFMDescriptor";
// the hash of the name "SubClass"
constexpr uint32_t sub_class_hash = 0xb148a560;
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

const GamebryoFile::Block& get_block(const GamebryoFile& file, uint32_t index, std::string_view type)
{
	if (index >= file.blocks.size() || file.blocks[index].type != type) throw FormatError(std::format("The character catalog has no {} with the number {}", type, index));
	return file.blocks[index];
}

// the bits of the property; all of them if it isn't there
uint64_t read_sub_classes(const GamebryoFile& file, uint32_t block)
{
	ByteReader reader(get_block(file, block, property_type).data);
	uint64_t sub_classes = ~uint64_t(0);
	const uint32_t count = reader.read_count(3 * sizeof(uint32_t));
	for (uint32_t i = 0; i < count; i++)
	{
		const uint32_t hash = reader.read_u32();
		const uint64_t low = reader.read_u32();
		const uint64_t high = reader.read_u32();
		if (hash == sub_class_hash) sub_classes = low | (high << 32u);
	}
	check_end(reader);
	return sub_classes;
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
	const uint32_t animation_count = reader.read_count(sizeof(uint32_t));
	for (uint32_t i = 0; i < animation_count; i++)
	{
		ByteReader animation(get_block(file, reader.read_u32(), animation_type).data);
		std::string name = get_string(file, animation.read_u32());
		prototype.animation_files.push_back({.name = std::move(name), .sub_classes = read_sub_classes(file, animation.read_u32())});
		check_end(animation);
	}
	const uint32_t slot_count = reader.read_count(2 * sizeof(uint32_t));
	for (uint32_t i = 0; i < slot_count; i++)
	{
		reader.read_u32();
		prototype.slots.push_back(read_slot(file, ByteReader(get_block(file, reader.read_u32(), slot_type).data)));
	}
	check_end(reader);
	return prototype;
}

void read_mesh(const GamebryoFile& file, ByteReader reader, CharacterCatalog& catalog)
{
	// the original's own file of it
	reader.read_u32();
	const std::string shape = get_string(file, reader.read_u32());
	// a byte, and the hash of the slot
	reader.read_bytes(1 + sizeof(uint32_t));
	const uint32_t count = reader.read_count(2 * sizeof(uint32_t));
	for (uint32_t i = 0; i < count; i++)
	{
		reader.read_u32();
		ByteReader entry(get_block(file, reader.read_u32(), entry_type).data);
		std::string name = formats::to_lower(get_string(file, entry.read_u32()));
		std::string texture = get_string(file, entry.read_u32());
		// each kind of character has the same ones
		if (!name.empty()) catalog.meshes.try_emplace(std::move(name), CharacterCatalog::Mesh{.shape = shape, .texture = std::move(texture)});
	}
	check_end(reader);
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
		if (block.type == mesh_type) read_mesh(file, ByteReader(block.data), catalog);
		if (block.type != template_type) continue;
		ByteReader reader(block.data);
		CharacterCatalog::Template character;
		character.name = get_string(file, reader.read_u32());
		reader.read_u32();
		const auto prototype = prototypes.find(reader.read_u32());
		if (prototype == prototypes.end()) throw FormatError(std::format("The character \"{}\" has no prototype", character.name));
		character.prototype = prototype->second;
		character.sub_classes = read_sub_classes(file, reader.read_u32());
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
