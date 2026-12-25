#include <algorithm>
#include <bit>
#include <cmath>
#include <concepts>
#include <format>
#include <limits>
#include <type_traits>

#include "formats/byte_reader.hpp"
#include "formats/error.hpp"
#include "game/records.hpp"

// Every transfer() below is used for both directions, so that what is written is always what is read.
namespace game
{
namespace
{
constexpr uint32_t magic = 0x56415344;
// 2: heroes have skills. All since the first one can be read.
constexpr uint32_t format_version = 22;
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
constexpr std::size_t header_size = 3 * sizeof(uint32_t) + sizeof(uint32_t);

void require(bool is_valid)
{
	if (!is_valid) throw formats::FormatError("The saved game is damaged");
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
template<class Archive>
void transfer(Archive& archive, story::Value& value);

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
void transfer(Archive& archive, story::Value& value)
{
	uint32_t kind = uint32_t(value.index());
	archive.transfer_word(kind);
	const auto transfer_as = [&]<class T>(T fallback)
	{
		T content = std::holds_alternative<T>(value) ? std::get<T>(value) : std::move(fallback);
		transfer(archive, content);
		value = std::move(content);
	};
	switch (kind)
	{
		case 0: value = std::monostate(); break;
		case 1: transfer_as(int32_t(0)); break;
		case 2: transfer_as(0.0f); break;
		case 3: transfer_as(std::string()); break;
		default: require(false);
	}
}

template<class Archive>
void transfer(Archive& archive, story::StoryMachine::GoalState& value)
{
	transfer_enum(archive, value, story::StoryMachine::GoalState::Completed);
}

template<class Archive>
void transfer_all(Archive& archive, auto&... values)
{
	(transfer(archive, values), ...);
}

template<class Archive>
void transfer(Archive& archive, LevelRequest& value)
{
	transfer_all(archive, value.level_directory, value.position, value.yaw);
}

template<class Archive>
void transfer(Archive& archive, rpg::ItemStack& value)
{
	transfer_all(archive, value.prototype, value.name, value.amount);
	require(value.amount >= 0);
	if (archive.version >= crafting_version) transfer_all(archive, value.enchantments, value.charms);
}

template<class Archive>
void transfer(Archive& archive, CharacterRecord& value)
{
	transfer_all(archive, value.is_on_stage, value.is_dead, value.can_attack, value.can_be_attacked, value.can_be_hurt, value.can_die, value.faction_attitudes, value.character_attitudes, value.script, value.dialog, value.place, value.walking_speed, value.running_speed, value.quest_mark, value.goods, value.gold, value.has_inventory, value.opinion);
	if (archive.version >= crafting_version) transfer(archive, value.lesson_limit);
	if (archive.version >= area_version) transfer_all(archive, value.is_fixed, value.leader);
	if (archive.version >= stone_version) transfer(archive, value.outfit);
	if (archive.version >= opinion_version) transfer(archive, value.faction_opinions);
	// the story always sets both
	else value.faction_opinions = value.faction_attitudes;
}

template<class Archive>
void transfer(Archive& archive, ItemRecord& value)
{
	transfer_all(archive, value.is_on_stage, value.is_locked, value.is_open, value.can_be_used, value.position, value.owner, value.contents, value.has_treasure);
	if (archive.version >= motion_version) transfer_all(archive, value.animation, value.animation_tick);
	if (archive.version >= destruction_version) transfer(archive, value.is_destroyed);
}

template<class Archive>
void transfer(Archive& archive, EncounterRecord& value)
{
	transfer_all(archive, value.choice, value.round, value.tick, value.is_prevented);
}

template<class Archive>
void transfer(Archive& archive, ItemMove& value)
{
	transfer_all(archive, value.item, value.start, value.end, value.tick, value.seconds, value.is_smooth);
	if (archive.version >= area_version) transfer(archive, value.vanishes);
}

template<class Archive>
void transfer(Archive& archive, ShownPath& value)
{
	transfer_all(archive, value.level_directory, value.start, value.end, value.spacing, value.scenery);
	require(std::isfinite(value.spacing) && value.spacing >= 1.0f);
}

template<class Archive>
void transfer(Archive& archive, DroppedBag& value)
{
	transfer_all(archive, value.level_directory, value.position, value.contents);
}

template<class Archive>
void transfer(Archive& archive, Timer& value)
{
	transfer_all(archive, value.name, value.end_tick);
}

template<class Archive>
void transfer(Archive& archive, LaterEvent& value)
{
	transfer_all(archive, value.tick, value.name, value.parameters);
}

template<class Archive>
void transfer(Archive& archive, Registration& value)
{
	transfer_all(archive, value.area, value.character, value.is_inside);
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
}

template<class Archive>
void transfer(Archive& archive, StoryLight& value)
{
	transfer_all(archive, value.level_directory, value.position, value.color, value.inner_radius, value.outer_radius, value.min_part, value.max_part);
}

template<class Archive>
void transfer(Archive& archive, TrapRun& value)
{
	transfer_all(archive, value.trap, value.step, value.tick);
}

template<class Archive>
void transfer(Archive& archive, ScreenTint& value)
{
	transfer_all(archive, value.middle, value.edge);
}

template<class Archive>
void transfer(Archive& archive, Staging& value)
{
	transfer_all(archive, value.broken_traps, value.trap_runs, value.lights, value.carried_lights, value.sound_points, value.tint, value.creature_bonus, value.is_dragon_slow);
}

template<class Archive>
void transfer(Archive& archive, Summon& value)
{
	transfer_all(archive, value.name, value.end_tick);
}

template<class Archive>
void transfer(Archive& archive, LastingEffect& value)
{
	transfer_enum(archive, value.effect.carrier, Effect::Carrier::Trigger);
	transfer_all(archive, value.effect.name, value.effect.object, value.effect.position, value.effect.yaw, value.effect.height, value.ending);
}

template<class Archive>
void transfer(Archive& archive, SaveData::Present& value)
{
	transfer_all(archive, value.name, value.prototype, value.memory.position, value.memory.yaw, value.memory.health, value.memory.is_dead, value.memory.start_position);
}

template<class Archive>
void transfer(Archive& archive, SaveData& value)
{
	transfer_enum(archive, value.episode, world::Episode::FlamesOfVengeance);
	transfer_all(archive, value.place, value.story.goals, value.story.facts, value.story.random, value.character_records, value.item_records, value.hidden_scenery, value.global_events, value.dialog_flags, value.faction_attitudes, value.timers, value.later_events, value.registrations, value.quest_log, value.heroes, value.characters, value.created_count, value.random, value.tick_count);
	require(value.heroes.size() == 1);
	if (archive.version >= marker_version) transfer(archive, value.known_markers);
	if (archive.version >= effect_version) transfer(archive, value.lasting_effects);
	if (archive.version >= shrine_version) transfer(archive, value.closed_shrines);
	if (archive.version >= summon_version) transfer(archive, value.summons);
	if (archive.version >= dragon_version) transfer_all(archive, value.can_be_dragon, value.disabled_dragon_zones);
	if (archive.version >= crafting_version) transfer(archive, value.known_formulas);
	if (archive.version >= creature_version) transfer(archive, value.has_creature);
	if (archive.version >= motion_version) transfer_all(archive, value.item_moves, value.item_links, value.passengers);
	if (archive.version >= area_version) transfer_all(archive, value.choosy_areas, value.lighting);
	if (archive.version >= encounter_version) transfer(archive, value.encounters);
	if (archive.version >= stone_version) transfer_all(archive, value.lamps, value.can_use_dragon_stone, value.dragon_stone_return);
	if (archive.version >= countdown_version) transfer_all(archive, value.countdown, value.crews, value.watchers);
	if (archive.version >= escort_version) transfer_all(archive, value.escorts, value.shown_paths);
	if (archive.version >= staging_version) transfer(archive, value.staging);
	if (archive.version >= bag_version) transfer(archive, value.dropped_bags);
}

// FNV-1a; against damage, not against cheating
uint32_t get_checksum(std::span<const std::byte> data)
{
	uint32_t hash = 2166136261u;
	for (const std::byte value : data) hash = (hash ^ std::to_integer<uint32_t>(value)) * 16777619u;
	return hash;
}
} // namespace

std::vector<std::byte> write_save(const SaveData& data)
{
	SaveData copy = data;
	Writer contents;
	transfer(contents, copy);
	Writer file;
	uint32_t first = magic;
	uint32_t version = format_version;
	uint32_t checksum = get_checksum(contents.data);
	uint32_t size = uint32_t(contents.data.size());
	file.transfer_word(first);
	file.transfer_word(version);
	file.transfer_word(checksum);
	file.transfer_word(size);
	file.data.insert(file.data.end(), contents.data.begin(), contents.data.end());
	return file.data;
}

SaveData read_save(std::span<const std::byte> file)
{
	formats::ByteReader header(file);
	if (header.read_u32() != magic) throw formats::FormatError("This isn't a saved game");
	const uint32_t version = header.read_u32();
	if (version < first_format_version || version > format_version) throw formats::FormatError(std::format("The saved game is of version {}, but only {} to {} can be continued", version, first_format_version, format_version));
	const uint32_t checksum = header.read_u32();
	const uint32_t size = header.read_u32();
	require(size == header.get_remaining());
	const std::span<const std::byte> contents = file.subspan(header_size);
	require(get_checksum(contents) == checksum);
	Reader reader(contents, version);
	SaveData data;
	transfer(reader, data);
	require(reader.is_at_end());
	return data;
}
} // namespace game
