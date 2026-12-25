#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <glm/glm.hpp>

#include "rpg/hero.hpp"
#include "sim/characters.hpp"
#include "story/story_machine.hpp"
#include "world/episode.hpp"

// What is kept about a campaign. All names are in lower case, items have their ids.
namespace game
{
struct LevelRequest
{
	std::string level_directory;
	glm::vec3 position{0.0f};
	float yaw = 0.0f;
};

// of heroes at the beginning of Flames of Vengeance
constexpr int experienced_level = 35;

// what the story changed about a character, wherever it is
struct CharacterRecord
{
	std::optional<bool> is_on_stage;
	bool is_dead = false;
	bool can_attack = true;
	bool can_be_attacked = true;
	bool can_be_hurt = true;
	bool can_die = true;
	// what it thinks of groups and characters, instead of what its group does
	std::map<std::string, int> faction_attitudes;
	std::map<std::string, int> character_attitudes;
	// what groups think of it, instead of what they think of its group
	std::map<std::string, int> faction_opinions;
	std::optional<std::string> script;
	std::optional<std::string> dialog;
	std::optional<LevelRequest> place;
	std::optional<float> walking_speed;
	std::optional<float> running_speed;
	// a mark above its head: 0 nothing, 1 has a quest, 2 waits for it, 3 has a reward
	int quest_mark = 0;
	// for sale: what it always has, and what the story gives it from time to time
	std::vector<rpg::ItemStack> goods;
	int gold = 0;
	bool has_inventory = false;
	// of the players; it lowers the prices
	int opinion = 0;
	// for trainers: up to which level of skills the story lets them teach everything
	int lesson_limit = 0;
	// whether it can't be moved, if the story has decided it
	std::optional<bool> is_fixed;
	// whom the story lets it follow; empty for nobody
	std::string leader;
	// weapons and armor that the story gave it to wear, by their prototypes in lower case
	std::vector<std::string> outfit;
};

struct ItemRecord
{
	std::optional<bool> is_on_stage;
	std::optional<bool> is_locked;
	bool is_open = false;
	bool can_be_used = true;
	// where the story has moved it to
	std::optional<glm::vec3> position;
	// the character or item that has it; empty if it lies in the level
	std::string owner;
	// what is in it; the treasure only comes to it when somebody opens it
	std::vector<rpg::ItemStack> contents;
	bool has_treasure = false;
	// the last one that it has played, such as "opening", and since when
	std::string animation;
	uint64_t animation_tick = 0;
	// only what was in it is left
	bool is_destroyed = false;
};

// A bag that a player has put down. Anybody can take what is in it.
struct DroppedBag
{
	std::string level_directory;
	glm::vec3 position{0.0f};
	std::vector<rpg::ItemStack> contents;
};

struct Timer
{
	std::string name;
	uint64_t end_tick = 0;
};

// what the story is told later
struct LaterEvent
{
	uint64_t tick = 0;
	std::string name;
	story::Tuple parameters;
};

// something that is only there to be seen, such as magic lights and blood
struct Effect
{
	enum class Carrier
	{
		// it is at its position
		None,
		Character,
		Item,
		Trigger
	};

	std::string name;
	Carrier carrier = Carrier::None;
	// in lower case; it is where that is
	std::string object;
	glm::vec3 position{0.0f};
	float yaw = 0.0f;
	// above it
	float height = 0.0f;
	// Where a beam ends. Those never last, so this isn't saved.
	std::optional<glm::vec3> end;
	// The height of the ground for a model that falls into pieces. That doesn't last either.
	std::optional<float> ground;
};

// one that stays until the story ends it
struct LastingEffect
{
	Effect effect;
	// what is shown then; may be empty
	std::string ending;
};

// a creature that a player has called
struct Summon
{
	std::string name;
	uint64_t end_tick = 0;
};

// the story wants to know when a character comes into an area
struct Registration
{
	std::string area;
	std::string character;
	bool is_inside = false;
};

// something that is on its way
struct ItemMove
{
	std::string item;
	glm::vec3 start{0.0f};
	glm::vec3 end{0.0f};
	uint64_t tick = 0;
	float seconds = 0.0f;
	// whether it begins and ends slowly
	bool is_smooth = false;
	// whether it is gone afterwards, like secret walls
	bool vanishes = false;
};

// a row of things that lead the players somewhere
struct ShownPath
{
	std::string level_directory;
	glm::vec3 start{0.0f};
	glm::vec3 end{0.0f};
	// between two of them, in meters
	float spacing = 0.0f;
	std::string scenery;
};

// a point where a group of enemies appears
struct EncounterRecord
{
	// which of the possible ones it is; none before it has appeared
	std::optional<int32_t> choice;
	// how many there have been at this point
	int32_t round = 0;
	// when it has appeared
	uint64_t tick = 0;
	// the story doesn't want anybody there
	bool is_prevented = false;
};

// a light that the story has put somewhere
struct StoryLight
{
	std::string level_directory;
	glm::vec3 position{0.0f};
	// as it shines at its brightest
	glm::vec3 color{0.0f};
	float inner_radius = 0.0f;
	float outer_radius = 0.0f;
	// it changes between these parts of its brightness
	float min_part = 1.0f;
	float max_part = 1.0f;
};

// a step of a trap that comes later
struct TrapRun
{
	// in lower case, and the number of the step
	std::string trap;
	uint64_t step = 0;
	uint64_t tick = 0;
};

// what the picture is multiplied with, in the middle and at the edges
struct ScreenTint
{
	glm::vec3 middle{1.0f};
	glm::vec3 edge{1.0f};
};

// what the story has changed about how a level looks, sounds and works
struct Staging
{
	std::set<std::string> broken_traps;
	std::vector<TrapRun> trap_runs;
	// by name
	std::map<std::string, StoryLight> lights;
	// the colors of those that characters carry, by the character
	std::map<std::string, glm::vec3> carried_lights;
	// that are switched on or off, by the name of the point
	std::map<std::string, bool> sound_points;
	std::optional<ScreenTint> tint;
	// Which necromancer looks after the hero's creature; none at the beginning.
	int creature_bonus = -1;
	bool is_dragon_slow = false;
};

// everything that a saved game has
struct SaveData
{
	// a character in the level where the players are
	struct Present
	{
		std::string name;
		// only of one that the story created
		std::string prototype;
		sim::CharacterMemory memory;
	};

	world::Episode episode = world::Episode::EgoDraconis;
	LevelRequest place;
	story::StoryMachine::State story;
	std::unordered_map<std::string, CharacterRecord> character_records;
	std::unordered_map<std::string, ItemRecord> item_records;
	std::unordered_set<std::string> hidden_scenery;
	std::set<std::string> global_events;
	std::unordered_map<std::string, std::set<std::string>> dialog_flags;
	std::map<std::pair<std::string, std::string>, int> faction_attitudes;
	std::vector<Timer> timers;
	std::vector<LaterEvent> later_events;
	std::vector<Registration> registrations;
	std::vector<std::pair<std::string, std::string>> quest_log;
	// on the map; nullopt in older saved games
	std::optional<std::set<std::string>> known_markers;
	std::vector<LastingEffect> lasting_effects;
	std::set<std::string> closed_shrines;
	std::vector<Summon> summons;
	// where the story allows it, except for these zones
	bool can_be_dragon = false;
	std::set<std::string> disabled_dragon_zones;
	// that somebody has explained
	std::set<std::string> known_formulas;
	// whether the hero's creature follows the hero
	bool has_creature = false;
	std::vector<ItemMove> item_moves;
	// what goes along with another item, by its name
	std::map<std::string, std::string> item_links;
	// the characters that a platform takes along, although they don't stand on it, by its name
	std::map<std::string, std::string> passengers;
	// those that only hurt whom the story registers
	std::set<std::string> choosy_areas;
	// what the story has chosen for the level, such as "Night"; may be empty
	std::string lighting;
	// by the name of the point
	std::map<std::string, EncounterRecord> encounters;
	// that the story has switched on or off: "<level directory>/<name>", in lower case
	std::map<std::string, bool> lamps;
	// the Dragon Stone works, and where it leads back to
	bool can_use_dragon_stone = true;
	std::optional<LevelRequest> dragon_stone_return;
	// that the players see running; only one at a time
	std::optional<Timer> countdown;
	// who flies along with a building, by its name
	std::map<std::string, std::string> crews;
	// the story wants to know when the first one sees the second one
	std::vector<std::pair<std::string, std::string>> watchers;
	// the buildings that the players have to protect, as they are called in the story
	std::set<std::string> escorts;
	std::vector<ShownPath> shown_paths;
	Staging staging;
	// by "dropped/<number>"
	std::map<std::string, DroppedBag> dropped_bags;
	std::vector<rpg::Hero> heroes;
	std::vector<Present> characters;
	uint64_t created_count = 0;
	uint64_t random = 0;
	uint64_t tick_count = 0;
	// Of somebody who has only played in the stories of others so far. There is nothing but the hero and the episode then.
	bool is_only_hero = false;
};

// Everything that several machines go on from together. A saved game only has the hero of the first player.
struct Snapshot
{
	struct Seat
	{
		// who it is for the network; the heroes are in the order of the seats
		uint32_t player = 0;
		rpg::Hero hero;
		// and where it looks; none for next to the first one
		std::optional<std::pair<glm::vec3, float>> place = std::nullopt;
	};

	SaveData save;
	uint64_t seed = 0;
	std::vector<Seat> seats;
};

std::vector<std::byte> write_save(const SaveData& data);
// Throws a FormatError if it is damaged or of a version that can't be continued.
SaveData read_save(std::span<const std::byte> file);
} // namespace game
