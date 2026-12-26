#include <algorithm>
#include <bit>
#include <cmath>
#include <concepts>
#include <format>
#include <limits>
#include <type_traits>

#include "formats/byte_reader.hpp"
#include "formats/error.hpp"
#include "game/game.hpp"
#include "game/archive.hpp"
#include "game/records.hpp"

namespace game
{
namespace
{
constexpr uint32_t magic = 0x56415344;
constexpr std::size_t header_size = 3 * sizeof(uint32_t) + sizeof(uint32_t);
} // namespace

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
void transfer(Archive& archive, LevelRequest& value)
{
	transfer_all(archive, value.level_directory, value.position, value.yaw);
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
	if (archive.version >= visitor_version) transfer(archive, value.is_only_hero);
}

namespace
{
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
	if (version < path_version)
	{
		for (rpg::Hero& hero : data.heroes)
		{
			hero.path = rpg::Path::Finished;
			if (!Game::is_intro(data.episode, data.place.level_directory)) continue;
			hero.path = rpg::Path::None;
			for (const std::string& event : data.global_events) hero.path = Game::find_path(event).value_or(hero.path);
		}
	}
	return data;
}
} // namespace game
