#pragma once

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <glm/glm.hpp>

#include "formats/byte_reader.hpp"
#include "formats/error.hpp"
#include "rpg/hero.hpp"
#include "rpg/inventory.hpp"

// How saved games and what is sent to other machines are written and read. Every transfer() is used for both directions, so that what is written is always what is read.
// Those for other structures have to be in this namespace as well, or the ones for containers don't find them.
namespace game
{
// 2: heroes have skills. All since the first one can be read.
constexpr uint32_t format_version = 24;
constexpr uint32_t first_format_version = 1;
constexpr uint32_t skill_version = 2;
constexpr uint32_t marker_version = 3;
constexpr uint32_t effect_version = 4;
constexpr uint32_t shrine_version = 5;
constexpr uint32_t summon_version = 6;
constexpr uint32_t dragon_version = 7;
constexpr uint32_t look_version = 8;
constexpr uint32_t crafting_version = 9;
constexpr uint32_t creature_version = 10;
constexpr uint32_t motion_version = 11;
constexpr uint32_t area_version = 12;
constexpr uint32_t encounter_version = 13;
constexpr uint32_t stone_version = 14;
constexpr uint32_t opinion_version = 15;
constexpr uint32_t countdown_version = 16;
constexpr uint32_t destruction_version = 17;
constexpr uint32_t escort_version = 18;
constexpr uint32_t staging_version = 19;
constexpr uint32_t weapon_version = 20;
constexpr uint32_t bag_version = 21;
constexpr uint32_t voice_version = 22;
constexpr uint32_t visitor_version = 23;
constexpr uint32_t path_version = 24;

inline void require(bool is_valid)
{
	if (!is_valid) throw formats::FormatError("The data of the game is damaged");
}

class Writer
{
public:
	static constexpr bool is_reading = false;
	static constexpr uint32_t version = format_version;
	std::vector<std::byte> data;

	void transfer_word(uint32_t& value)
	{
		for (int i = 0; i < 4; i++) data.push_back(std::byte(value >> (8 * i)));
	}
	void transfer_text(std::string& text)
	{
		uint32_t size = uint32_t(text.size());
		transfer_word(size);
		for (const char c : text) data.push_back(std::byte(c));
	}
	uint32_t transfer_count(std::size_t count)
	{
		uint32_t size = uint32_t(count);
		transfer_word(size);
		return size;
	}
};

class Reader
{
public:
	static constexpr bool is_reading = true;

	const uint32_t version;

	Reader(std::span<const std::byte> data, uint32_t version) : version(version), reader(data) {}

	void transfer_word(uint32_t& value) { value = reader.read_u32(); }
	void transfer_text(std::string& text) { text = std::string(reader.read_string()); }
	// everything takes up at least a byte, so damaged counts can't ask for much memory
	uint32_t transfer_count(std::size_t) { return reader.read_count(1); }
	bool is_at_end() const { return reader.get_remaining() == 0; }

private:
	formats::ByteReader reader;
};

template<class Archive>
void transfer(Archive& archive, uint64_t& value)
{
	uint32_t low = uint32_t(value);
	uint32_t high = uint32_t(value >> 32u);
	archive.transfer_word(low);
	archive.transfer_word(high);
	value = low | uint64_t(high) << 32u;
}

template<class Archive>
void transfer(Archive& archive, int& value)
{
	uint32_t bits = std::bit_cast<uint32_t>(value);
	archive.transfer_word(bits);
	value = std::bit_cast<int>(bits);
}

template<class Archive>
void transfer(Archive& archive, uint32_t& value)
{
	archive.transfer_word(value);
}

template<class Archive>
void transfer(Archive& archive, int64_t& value)
{
	uint64_t bits = std::bit_cast<uint64_t>(value);
	transfer(archive, bits);
	value = std::bit_cast<int64_t>(bits);
}

template<class Archive>
void transfer(Archive& archive, bool& value)
{
	uint32_t bits = value ? 1 : 0;
	archive.transfer_word(bits);
	require(bits <= 1);
	value = bits == 1;
}

template<class Archive>
void transfer(Archive& archive, float& value)
{
	uint32_t bits = std::bit_cast<uint32_t>(value);
	archive.transfer_word(bits);
	value = std::bit_cast<float>(bits);
	if (Archive::is_reading) require(std::isfinite(value));
}

template<class Archive>
void transfer(Archive& archive, std::string& value)
{
	archive.transfer_text(value);
}

template<class Archive>
void transfer(Archive& archive, glm::vec3& value)
{
	for (int i = 0; i < 3; i++) transfer(archive, value[i]);
}

template<class Archive, class Enum>
void transfer_enum(Archive& archive, Enum& value, Enum last)
{
	uint32_t number = uint32_t(value);
	archive.transfer_word(number);
	require(number <= uint32_t(last));
	value = Enum(number);
}

// those of containers find each other and the ones for structures, as the archive belongs to this namespace
template<class Archive, class T>
void transfer(Archive& archive, std::optional<T>& value);
template<class Archive, class T>
void transfer(Archive& archive, std::vector<T>& values);
template<class Archive, class First, class Second>
void transfer(Archive& archive, std::pair<First, Second>& value);

template<class Archive, class T>
void transfer(Archive& archive, std::optional<T>& value)
{
	bool is_there = value.has_value();
	transfer(archive, is_there);
	if (!is_there) return;
	if (!value) value.emplace();
	transfer(archive, *value);
}

template<class Archive, class T>
void transfer(Archive& archive, std::vector<T>& values)
{
	const uint32_t count = archive.transfer_count(values.size());
	if (Archive::is_reading) values.clear();
	for (uint32_t i = 0; i < count; i++)
	{
		if (Archive::is_reading) values.emplace_back();
		transfer(archive, values[i]);
	}
}

template<class Archive, class First, class Second>
void transfer(Archive& archive, std::pair<First, Second>& value)
{
	transfer(archive, value.first);
	transfer(archive, value.second);
}

// maps and sets, whose keys can't be changed in place
template<class Archive, class Container>
	requires requires { typename Container::key_type; }
void transfer(Archive& archive, Container& container)
{
	constexpr bool is_map = requires { typename Container::mapped_type; };
	using Key = typename Container::key_type;
	const uint32_t count = archive.transfer_count(container.size());
	if constexpr (Archive::is_reading)
	{
		container.clear();
		for (uint32_t i = 0; i < count; i++)
		{
			Key key;
			transfer(archive, key);
			if constexpr (is_map)
			{
				typename Container::mapped_type value{};
				transfer(archive, value);
				container.insert_or_assign(std::move(key), std::move(value));
			}
			else container.insert(std::move(key));
		}
	}
	else
	{
		// in order, so that the same game always gives the same file
		std::vector<Key> keys;
		for (const auto& entry : container)
		{
			if constexpr (is_map) keys.push_back(entry.first);
			else keys.push_back(entry);
		}
		std::ranges::sort(keys);
		for (Key& key : keys)
		{
			transfer(archive, key);
			if constexpr (is_map) transfer(archive, container.at(key));
		}
	}
}

template<class Archive>
void transfer_all(Archive& archive, auto&... values)
{
	(transfer(archive, values), ...);
}

template<class Archive>
void transfer(Archive& archive, rpg::ItemStack& value)
{
	transfer_all(archive, value.prototype, value.name, value.amount);
	require(value.amount >= 0);
	if (archive.version >= crafting_version) transfer_all(archive, value.enchantments, value.charms);
}

template<class Archive>
void transfer(Archive& archive, rpg::Hero& value)
{
	constexpr int max_level = 100;
	transfer_all(archive, value.is_female, value.level, value.experience, value.stat_points, value.skill_points, value.gold, value.stats.vitality, value.stats.strength, value.stats.dexterity, value.stats.intelligence, value.stats.spirit, value.health, value.mana);
	require(value.level >= 1 && value.level <= max_level);
	std::vector<rpg::ItemStack> bag = value.inventory.get_bag();
	std::map<std::string, rpg::ItemStack> worn = value.inventory.get_worn();
	transfer_all(archive, bag, worn);
	if (Archive::is_reading) value.inventory = rpg::Inventory(std::move(bag), std::move(worn));
	if (archive.version < skill_version) return;
	transfer_all(archive, value.skills, value.cooldowns);
	for (std::string& slot : value.slots) transfer(archive, slot);
	if (archive.version >= look_version) transfer_all(archive, value.head, value.hair);
	if (archive.version >= voice_version) transfer_all(archive, value.voice, value.given_skills);
	if (archive.version >= crafting_version) transfer(archive, value.skill_caps);
	if (archive.version >= creature_version) transfer(archive, value.creature);
	if (archive.version >= area_version) transfer(archive, value.dragon_points);
	if (archive.version >= weapon_version) transfer_all(archive, value.other_weapons, value.has_second_weapons);
	if (archive.version < path_version) return;
	transfer_enum(archive, value.path, rpg::Path::Finished);
}
} // namespace game
