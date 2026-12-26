#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <glm/glm.hpp>

#include "formats/game_files.hpp"
#include "formats/osiris.hpp"
#include "game/dialog_player.hpp"
#include "game/records.hpp"
#include "model/loader.hpp"
#include "rpg/hero.hpp"
#include "rpg/random.hpp"
#include "rpg/skills.hpp"
#include "sim/collision.hpp"
#include "sim/navigation.hpp"
#include "sim/simulation.hpp"
#include "story/story_machine.hpp"
#include "world/hero_presets.hpp"
#include "world/characters.hpp"
#include "world/encounters.hpp"
#include "world/episode.hpp"
#include "world/factions.hpp"
#include "world/effects.hpp"
#include "world/item_data.hpp"
#include "world/maps.hpp"
#include "world/items.hpp"
#include "world/level.hpp"
#include "world/quests.hpp"
#include "world/skills.hpp"
#include "world/traps.hpp"
#include "world/triggers.hpp"

namespace game
{
// how a hero looks and sounds; the names are those of meshes, see rpg::Hero
struct HeroLook
{
	bool is_female = false;
	std::string head;
	std::string hair;
	std::string voice;
};

// What a player wants during a tick; all that a player's machine has to send.
struct PlayerInput
{
	sim::PlayerInput movement;
	// with what is nearest
	bool interacts = false;
	// goes on with a dialog without waiting
	bool skips = false;
	// takes one of the choices of a dialog or a message
	std::optional<uint32_t> choice;
	// what is done with items and points
	struct Command
	{
		enum class Kind : uint8_t
		{
			// out of the container that is open; the number is that of the stack
			Take,
			TakeAll,
			CloseContainer,
			// what has this number in the bag; food and potions are used up
			Wear,
			// the best thing in the bag that gives back health or mana
			RestoreHealth,
			RestoreMana,
			// what is in this slot
			TakeOff,
			// puts what has this number in the bag onto the ground, for anybody
			Drop,
			// all that the player wants of a reward; the number has a bit for each of its choices
			TakeRewards,
			// one of the stats, in the order of rpg::Stats
			RaiseStat,
			// gives a point back
			LowerStat,
			// the skill whose name is in the slot's place
			Learn,
			// puts that skill into the slot with this number; none empties it
			SetSlot,
			// gives a level of a skill back for its point
			Unlearn,
			// one of the trader's goods, or one of what is in the bag
			Buy,
			Sell,
			CloseTrade,
			// in a workshop: a lesson with the number, the potion of the formula in the slot's place, and that formula or a charm for the item in "target" (or in the bag)
			TakeLesson,
			Brew,
			Enchant,
			CloseWorkshop,
			// gives the creature the limb in the slot's place
			AttachLimb,
			// takes the other set of weapons
			SwitchWeapons,
			// lets the creature come, or go
			CallCreature,
			// to one of the shrines that can be chosen
			Travel,
			CloseShrine,
			// becomes a dragon, or a human again
			ChangeForm,
			// comes along to another level, or doesn't want to
			Agree,
			Decline
		};

		Kind kind = Kind::Take;
		uint32_t number = 0;
		// Of Take, it may be the prototype that is meant, as others may take something out of the same bag at the same time.
		std::string slot;
		// of Enchant: the slot in which it is worn; empty for the bag
		std::string target = {};
	};
	std::optional<Command> command;
	// one of the slots with skills
	std::optional<uint32_t> skill;
	// The video is over, or nobody wants to see the rest. Only the first player decides this, like the next one.
	bool ends_video = false;
	// what was chosen for the hero, which ends its creation
	std::optional<HeroLook> look;
};

// something that a player could use
struct Target
{
	enum class Kind
	{
		Character,
		Item,
		// one who needs help
		Player,
		// that a player has put down
		DroppedBag
	};

	Kind kind = Kind::Item;
	// among the characters of the simulation, the items of the level, the players or the dropped bags
	std::size_t index = 0;
};

// a look at something that the story wants to show
struct CameraShot
{
	glm::vec3 position{0.0f};
	// of length 1
	glm::vec3 direction{0.0f, 1.0f, 0.0f};
	// across the picture in degrees
	float field_of_view = 90.0f;
};

// what somebody gets for a quest, or can choose of it
struct Reward
{
	struct Choice
	{
		std::vector<rpg::ItemStack> stacks;
		int experience = 0;
	};

	// the title of the quest
	std::string quest;
	// these are the player's already
	std::vector<rpg::ItemStack> gifts;
	int experience = 0;
	int gold = 0;
	std::vector<Choice> choices;
	// how many of them the player gets
	int left = 0;
};

struct Message
{
	std::string text;
	// one or two
	std::vector<std::string> buttons;
	// by which the story knows it
	std::string name;
	// if it has choices, the buttons are these, and Command::Kind::TakeRewards takes several at once
	std::optional<Reward> reward;
	// the player who answers; the others see it
	std::size_t player = 0;
};

// what the players have turned on; it isn't saved
struct Cheats
{
	bool is_invulnerable = false;
	bool has_free_skills = false;
	bool kills_at_once = false;
	bool is_flying = false;
	// everywhere
	bool is_dragon_allowed = false;
};

// the characters that a story mentions, by their names in lower case
std::unordered_set<std::string> find_story_characters(const formats::OsirisStory& story);

// The whole campaign: the level where the players are, and everything that is kept while they are elsewhere. It shows nothing by itself. Levels are loaded by whoever
// runs it, as they are needed for the pictures as well.
class Game : private story::StoryHost
{
public:
	struct Setup
	{
		world::Episode episode = world::Episode::EgoDraconis;
		uint64_t seed = 0;
		// by the file of the model; may be null
		std::function<std::shared_ptr<const sim::AnimationTimes>(const std::string&)> get_animation_times;
		// Those of a woman or a man with this weapon, see sim::PlayerWeapon; may be null. All machines that play together need the same ones for each hero.
		std::function<std::shared_ptr<const sim::AnimationTimes>(bool is_female, const std::string& weapon)> get_player_animation_times;
		// Whether somebody shows videos and the creation of heroes. Otherwise, they are over at once.
		bool has_interface = false;
		// for what takes long to find out about levels; may be empty
		std::filesystem::path cache_directory = {};
	};

	// The files have to outlive it. Throws a std::runtime_error if the game has no story, a FormatError if it isn't valid.
	Game(const formats::GameFiles& files, Setup setup);
	~Game() override;
	Game(const Game&) = delete;
	Game& operator=(const Game&) = delete;

	// Begins the story. The first level is the one that is given, or else the usual one.
	void start(std::optional<LevelRequest> first_level);
	// Where the players have to go. Whoever runs the game loads the level and calls enter(); until then, nothing happens.
	const std::optional<LevelRequest>& get_level_request() const { return level_request; }
	// A player wants to go to another level, where everybody has to go together. Whoever is close by comes along without being asked.
	struct Departure
	{
		LevelRequest place;
		std::size_t player = 0;
		glm::vec3 position{0.0f};
		uint64_t end_tick = 0;
		// by player
		std::vector<bool> has_agreed;
		// by the Dragon Stone, which leads back to this place afterwards, if there is one
		bool uses_dragon_stone = false;
		std::optional<LevelRequest> stone_return;
	};
	const std::optional<Departure>& get_departure() const { return departure; }
	float get_departure_seconds() const { return departure && departure->end_tick > tick_count ? float(departure->end_tick - tick_count) * sim::seconds_per_tick : 0.0f; }
	void request_level(LevelRequest request) { level_request = std::move(request); }
	// the level has to stay until the next one
	void enter(const world::Level& level);
	void tick(std::span<const PlayerInput> inputs);

	// The video that the story wants to show, as a file in the game's directory for them. Nothing else happens until end_video(). Null if there is none.
	const std::string* get_video() const { return videos.empty() ? nullptr : &videos.front(); }
	void end_video();
	// a place where somebody helps with things or skills
	struct Workshop
	{
		enum class Kind
		{
			Training,
			Alchemy,
			Enchanting,
			Necromancy
		};
		Kind kind = Kind::Training;
		// in lower case; only for training
		std::string trainer;
	};

	// What the players should choose about their hero. Nothing should happen until end_creation().
	enum class Creation
	{
		// everything, for a new game
		New,
		// only how the hero looks
		Look
	};
	std::optional<Creation> get_creation() const { return creation; }
	void end_creation();

	// not while something goes on that isn't saved, such as a fight or a dialog
	bool can_save() const { return can_share(0); }
	// the story's beginning, where the heroes choose their ways
	bool is_intro() const { return is_intro(setup.episode, level_request ? level_request->level_directory : level_name); }
	static bool is_intro(world::Episode episode, const std::string& level_directory);
	// the way that somebody chooses with an event of the story
	static std::optional<rpg::Path> find_path(const std::string& event);
	void choose_path(std::size_t player, rpg::Path path);
	// whether everybody has chosen one; tells who still has to
	bool can_leave_intro();
	// The same for take_snapshot(). What the players of these bits do doesn't matter, as they are gone.
	bool can_share(uint32_t ignored_players) const;
	// Whether the game should be saved now, as the story has got further. Only once for each time.
	bool take_autosave_request();
	SaveData save();
	// Afterwards, a level is requested. Throws a FormatError if it belongs to another story.
	void load(SaveData data);
	// The whole game for other machines. Only when it can be shared. The players are those of the network, in the order of the heroes.
	uint64_t get_seed() const { return setup.seed; }
	Snapshot take_snapshot(std::span<const uint32_t> players);
	// Like load(), with all heroes. Every machine has to do it, also the one that it comes from: only then are they really the same.
	void load(Snapshot snapshot);
	// for a moment, on the screen
	void show_notice(std::string text);

	// For looking at the game without playing it through, see cheats.cpp.
	Cheats& get_cheats() { return cheats; }
	// leaves everything that goes on; a level is requested
	void travel(LevelRequest place);
	// Lets all groups of enemies of the level appear at once, for tests. Tells how many enemies there are.
	std::size_t begin_all_encounters();
	void set_hero(rpg::Hero hero);
	// for a new game, before the first tick
	void set_hero_look(HeroLook look);
	// lets the hero begin with everything that belongs to the preset
	void begin_as(const world::HeroPreset& preset);
	// what everybody has in Flames of Vengeance, whose points the player spends
	void begin_experienced();
	void set_hero_level(int new_level);
	void add_to_hero(int stat_points, int skill_points, int gold);
	void heal_hero();
	void hurt_player(std::size_t player, float damage);
	void teach_all_skills();
	// anywhere; a trainer is found for training
	void open_workshop(Workshop::Kind kind);
	// with some limbs for the hero's level
	void give_creature();
	// for all potions and enchantments, with the formulas
	void give_ingredients();
	void give(const std::string& prototype, int amount);
	// what fits the hero's level
	void equip_hero();
	void kill_enemies(float distance);
	void show_all_markers();
	// What the original's makers could type to get to a scene, such as "zep". Some are the ends of camera shots.
	std::vector<std::string> list_story_commands() const;
	void send_story_command(const std::string& command);

	// null before the first level
	sim::Simulation* get_simulation() { return simulation.get(); }
	const sim::Collision* get_collision() const { return collision.get(); }
	// Another simulation of the level with a single player and nobody else, to find out where a player will be soon. Only valid until the next level.
	std::unique_ptr<sim::Simulation> make_predictor() const;
	world::Episode get_episode() const { return setup.episode; }
	// null if the players don't talk to anybody
	const DialogPlayer* get_dialog() const { return dialog.get(); }
	// what characters say while the game goes on
	const std::vector<std::unique_ptr<DialogPlayer>>& get_remarks() const { return remarks; }
	// the character of the level that says the lines of a speaker; none if it is a player or somebody who isn't there
	std::optional<std::size_t> find_actor(const DialogPlayer& player, const std::string& speaker) const;
	struct Speaker
	{
		glm::vec3 position{0.0f};
		float yaw = 0.0f;
	};
	// where a speaker of the dialog is; nullopt if it isn't in the level
	std::optional<Speaker> find_speaker(const std::string& speaker) const;
	// the same for any dialog or remark
	std::optional<Speaker> find_speaker(const DialogPlayer& player, const std::string& speaker) const;
	// that the story wants to be heard; whoever has loudspeakers does it
	struct Sound
	{
		enum class Kind
		{
			// is played
			Event,
			LoadBank,
			UnloadBank,
			// what is heard at a place ends
			// of a place in the level
			StopPoint,
			StartPoint
		};

		Kind kind = Kind::Event;
		std::string name;
		// if there is no such event; may be empty
		std::string other_name;
		// the character or the item that it comes from, in lower case; empty if it is everywhere
		std::string object;
		bool is_item = false;
	};
	// since the last call
	std::vector<Sound> take_sounds() { return std::exchange(sounds, {}); }
	// nullopt if it isn't in the level
	std::optional<glm::vec3> find_place(const Sound& sound) const;
	// what has begun since the last call and ends by itself
	std::vector<Effect> take_effects() { return std::exchange(effects, {}); }
	// a blow, for the number that shows its damage
	struct Hit
	{
		// above whoever was hit
		glm::vec3 position{0.0f};
		float damage = 0.0f;
		bool is_critical = false;
		// otherwise, it was somebody whom a player has hit
		bool is_player = false;
		// among the simulation's characters if it isn't a player
		std::size_t character = 0;
	};
	// since the last call
	std::vector<Hit> take_hits() { return std::exchange(hits, {}); }
	const std::vector<LastingEffect>& get_lasting_effects() const { return lasting_effects; }
	struct EffectPlace
	{
		glm::vec3 position{0.0f};
		float yaw = 0.0f;
	};
	// nullopt if it isn't in the level
	std::optional<EffectPlace> find_place(const Effect& effect) const;
	// one for everybody comes before one that is only for this player
	const std::optional<Message>& get_message(std::size_t player) const { return message ? message : sessions.at(player).message; }
	// a hint for the player; empty if there is none
	const std::string& get_hint() const { return hint; }
	// what has just happened, such as what was found; empty most of the time
	const std::string& get_notice(std::size_t player) const { return sessions.at(player).notice; }
	std::optional<Target> find_target(std::size_t player) const;
	bool is_item_visible(const world::Item& item) const;
	// what a character has to say at the moment; empty for nothing
	std::string get_dialog_name(std::size_t character) const;
	// an animation that an item plays or has played, and for how long; it stays at its end
	struct ItemMotion
	{
		std::string name;
		float seconds = 0.0f;
	};
	// the number is that in the level
	std::optional<ItemMotion> find_motion(std::size_t item) const;
	// Whether anything is on its way. Then get_item_transform() changes all the time.
	bool has_moving_items() const { return !item_moves.empty(); }
	// Somebody joins, next to the first player. Returns the number of the new one.
	// One that has nothing at all yet gets what everybody begins with in this story.
	std::size_t add_player(rpg::Hero hero);
	std::size_t get_player_count() const { return heroes.size(); }
	// who chooses in the dialog
	std::size_t get_talker() const { return talker; }
	// how effects, sounds and the story call the players: "player" for the first one, "player/1" for the next one
	static std::string get_player_name(std::size_t player);
	static std::optional<std::size_t> find_player(const std::string& name);
	const rpg::Hero& get_hero(std::size_t player) const { return heroes.at(player); }
	const world::ItemData& get_item_data() const { return item_data; }
	const world::SkillData& get_skill_data() const { return skill_data; }
	// what a player's character wears, for its model
	model::Outfit get_outfit(std::size_t player, bool holds_weapons) const;
	// the ending of the animations for what is in the hands
	std::string get_weapon_name(std::size_t player) const;
	// see rpg::get_weapon_sound()
	std::string get_weapon_sound(std::size_t player) const;
	bool is_dead(std::size_t player) const { return heroes.at(player).health <= 0.0f; }
	// what is left of a character that has died
	bool has_loot(std::size_t player, std::size_t character) const;
	// what is marked with a bag: the dead who had something, and what was in destroyed things
	struct Loot
	{
		std::string id;
		glm::vec3 position{0.0f};
	};
	std::vector<Loot> list_loot(std::size_t player) const;
	// not if the story or a quest needs it
	std::string get_title(const rpg::ItemStack& stack) const;
	bool can_drop(const rpg::ItemStack& stack) const;
	// whether it can be used with one of the number keys
	bool can_be_in_slot(const std::string& prototype) const;
	const std::map<std::string, DroppedBag>& get_dropped_bags() const { return dropped_bags; }
	// how far a player is with helping a fallen one, or with being helped, from 0 to 1; nullopt if nobody helps
	std::optional<float> get_help_progress(std::size_t player) const;
	// only a saved game helps then
	bool is_everybody_dead() const;
	// the character that everything flies to that the player shoots now
	std::optional<std::size_t> find_focus(std::size_t player, glm::vec3 aim) const;
	// the ticks of the game when a player was hit last
	uint64_t get_last_hit_tick(std::size_t player) const { return sessions.at(player).last_hit_tick; }
	uint64_t get_tick_count() const { return tick_count; }
	// The same for games that are the same. Machines that play together compare it, as each of them runs the whole game with the inputs of everybody.
	uint64_t get_checksum() const;
	// changes whenever that does
	uint64_t get_outfit_version(std::size_t player) const { return sessions.at(player).outfit_version; }
	// what the player trades with somebody
	struct Trade
	{
		std::string title;
		const std::vector<rpg::ItemStack>* goods = nullptr;
		int gold = 0;
	};
	// nullopt if there is no trade
	std::optional<Trade> get_trade(std::size_t player) const;
	const std::optional<Workshop>& get_workshop(std::size_t player) const { return sessions.at(player).workshop; }
	// how black the story wants the picture to be, from 0 to 1
	float get_darkness() const;
	// how much the camera shakes, from 0 to 1
	float get_shaking() const;
	// the seconds until something happens that the players should know about
	std::optional<float> get_countdown() const;
	struct Waypoint
	{
		glm::vec3 position{0.0f};
		// where it leads to
		glm::vec3 direction{0.0f, 1.0f, 0.0f};
		std::string scenery;
	};
	// that lead the players somewhere in this level
	std::vector<Waypoint> list_waypoints() const;
	// the characters here that the players have to protect
	std::vector<std::size_t> list_escorts() const;
	// a light that the story has put into this level, or that somebody carries
	struct Light
	{
		glm::vec3 position{0.0f};
		glm::vec3 color{0.0f};
		float inner_radius = 0.0f;
		float outer_radius = 0.0f;
	};
	std::vector<Light> list_lights() const;
	// the names of what hurts a player for a while, for effects
	std::vector<std::string> get_burn_looks(std::size_t player) const;
	const std::optional<ScreenTint>& get_tint() const { return staging.tint; }
	// whether the story has switched it on or off
	std::optional<bool> is_sound_point_on(const std::string& name) const;
	// The last video of the story has been shown.
	bool is_story_over() const { return has_ended; }
	// the name of the light that the level has now; empty for the usual one
	const std::string& get_lighting() const { return lighting; }
	// whether the story has switched a lamp of this level on or off; the name is in lower case
	std::optional<bool> is_lamp_on(const std::string& name) const;
	// changes with them
	uint64_t get_lamp_version() const { return lamp_version; }
	// of the trainer in the workshop
	std::vector<world::Lesson> get_lessons(std::size_t player) const;
	// those that somebody has explained, and those in the bag; only for potions, or only for enchanting
	std::vector<std::string> get_formulas(std::size_t player, bool for_potions) const;
	// for a single one; 0 if it can't be traded
	int get_buying_price(std::size_t player, const rpg::ItemStack& stack) const;
	int get_selling_price(const rpg::ItemStack& stack) const;
	// what is in the container that is open; null if none is
	const std::vector<rpg::ItemStack>* get_open_container(std::size_t player) const;
	// in lower case
	bool is_scenery_visible(const std::string& name) const { return !hidden_scenery.contains(name); }
	// changes whenever something else can be seen
	uint64_t get_visibility_version() const { return visibility_version; }
	// nullopt for the usual view
	std::optional<CameraShot> get_camera_shot() const { return camera_shot; }
	// Where an item is. The story moves some of them.
	glm::mat4 get_item_transform(const world::Item& item) const;
	// the player can only watch
	bool is_cutscene() const { return cutscene; }
	struct QuestEntry
	{
		const world::Quest* quest = nullptr;
		const world::Quest::Status* status = nullptr;
	};
	// the newest one comes last
	std::vector<QuestEntry> get_quests() const;
	// The shrine that is used, null if there is none, and where one can go from there.
	const world::Shrine* get_open_shrine(std::size_t player) const { return sessions.at(player).open_shrine; }
	std::vector<const world::Shrine*> get_destinations(std::size_t player) const;
	bool is_dragon(std::size_t player) const;
	// whether there is any reason to think about the dragon yet
	bool knows_dragon(std::size_t player) const { return is_dragon(player) || can_be_dragon || cheats.is_dragon_allowed || knows_dragon_skill(player); }
	const world::MapData& get_map_data() const { return map_data; }
	bool is_marker_known(const world::Marker& marker) const { return known_markers.contains(marker.name); }
	bool has_event(const std::string& name) const { return global_events.contains(name); }
	const story::StoryMachine& get_story() const { return *story_machine; }
	// what isn't as it should be, for the log
	std::vector<std::string> take_problems();

private:
	using Values = std::span<const story::Value>;


	const formats::GameFiles& files;
	Setup setup;
	formats::OsirisStory story;
	std::unique_ptr<story::StoryMachine> story_machine;
	// whom it mentions, by their names in lower case
	std::unordered_set<std::string> story_characters;
	std::unordered_map<std::string, void (Game::*)(Values)> story_calls;
	std::unordered_map<std::string, world::Character> all_characters;
	std::unordered_map<std::string, world::Character> character_prototypes;
	world::Triggers triggers;
	world::Traps traps;
	std::unordered_map<std::string, world::Path> paths;
	std::unordered_map<std::string, world::Quest> quests;
	std::unordered_map<std::string, std::string> hints;
	world::ItemData item_data;
	world::SkillData skill_data;
	std::vector<world::DragonStats> dragon_stats;
	world::MapData map_data;
	world::EffectData effect_data;
	// the story changes them
	world::Factions factions;
	world::Factions original_factions;
	std::map<std::pair<std::string, std::string>, int> faction_changes;
	// those that the story knows, and all keys
	std::unordered_map<std::string, world::ItemKind> known_items;

	// what is kept; all names are in lower case, items have their ids
	std::unordered_map<std::string, CharacterRecord> character_records;
	std::unordered_map<std::string, ItemRecord> item_records;
	std::unordered_set<std::string> hidden_scenery;
	std::set<std::string> global_events;
	// by dialog, the flags that belong to it
	std::unordered_map<std::string, std::set<std::string>> dialog_flags;
	std::vector<Timer> timers;
	std::vector<LaterEvent> later_events;
	std::vector<Registration> registrations;
	// names of quests and statuses, in the order in which they changed
	std::vector<std::pair<std::string, std::string>> quest_log;
	// by name
	std::set<std::string> known_markers;
	// the items of shrines that don't work at the moment
	std::set<std::string> closed_shrines;
	std::vector<Summon> summons;
	// Somebody who is something else for a while. Both are characters of the level, and only one can be seen. The game can't be saved then.
	struct Transformation
	{
		std::size_t character = 0;
		std::size_t form = 0;
		uint64_t end_tick = 0;
	};
	std::vector<Transformation> transformations;
	// the type of the hero's effect
	static constexpr std::string_view hiding_effect = "hiding";
	bool can_be_dragon = false;
	std::set<std::string> disabled_dragon_zones;
	std::vector<LastingEffect> lasting_effects;
	std::vector<Effect> effects;
	Cheats cheats;
	// by player
	std::vector<rpg::Hero> heroes{1};
	// one that was wanted while the last blow or skill still went on
	struct WantedSkill
	{
		uint32_t slot = 0;
		uint64_t end_tick = 0;
	};
	// what a player does at the moment; it isn't saved
	struct Session
	{
		// the skill whose animation plays, and where to
		std::string cast_skill;
		glm::vec3 cast_aim{0.0f};
		sim::CharacterId cast_target = sim::no_character;
		std::optional<WantedSkill> wanted_skill;
		// a blow out of a jump, once the player lands
		bool wants_jump_attack = false;
		bool was_swimming = false;
		bool was_hidden = false;
		// as a dragon: of its shield, in mana per second
		float shield_cost = 0.0f;
		// it spits fire
		bool is_breathing = false;
		uint64_t next_fire_tick = 0;
		uint64_t last_hit_tick = 0;
		uint64_t outfit_version = 0;
		// that the simulation knows
		std::optional<uint64_t> armed_version;
		std::optional<std::string> trader;
		std::optional<Workshop> workshop;
		std::optional<std::string> open_container;
		glm::vec3 open_container_position{0.0f};
		const world::Shrine* open_shrine = nullptr;
		glm::vec3 open_shrine_position{0.0f};
		std::string notice;
		uint64_t notice_end_tick = 0;
		// such as rewards, only for this player
		std::optional<Message> message;
		std::deque<Message> next_messages;
		// rewards that it may choose from, one after the other
		std::deque<Reward> offers;
		// What the first player finds is in the records of the items; the others find something of their own. By the item, or the body.
		std::unordered_map<std::string, std::vector<rpg::ItemStack>> contents;
		// a fallen player that it helps up, and since when
		std::optional<std::size_t> helped;
		uint64_t help_tick = 0;
		// nothing hurts somebody who has just got up
		uint64_t safe_end_tick = 0;
		// since when nobody has fought while it lies there
		uint64_t calm_tick = 0;
	};
	std::vector<Session> sessions{1};
	// The player whose deeds are looked at just now: what the story or a rule does to "the player" is meant for this one. The host if it is nobody's.
	std::size_t acting = 0;
	// lets somebody act as long as it exists
	class ActingGuard
	{
	public:
		ActingGuard(Game& game, std::size_t player) : game(game), before(std::exchange(game.acting, player)) {}
		~ActingGuard() { game.acting = before; }
		ActingGuard(const ActingGuard&) = delete;
		ActingGuard& operator=(const ActingGuard&) = delete;

	private:
		Game& game;
		std::size_t before;
	};
	// of those that the story let appear, for their names
	uint64_t created_count = 0;
	// those in this level
	std::unordered_set<std::string> created_characters;
	// in the level that is entered next, out of a saved game
	std::vector<SaveData::Present> returning_characters;
	bool returns = false;
	// where the players were
	std::vector<std::optional<std::pair<glm::vec3, float>>> returning_places;
	bool wants_autosave = false;
	std::deque<std::string> videos;
	rpg::Random random;
	uint64_t tick_count = 0;
	uint64_t visibility_version = 0;

	// the current level
	const world::Level* level = nullptr;
	// Whoever runs the game may load the next level into the same object, so its own name doesn't tell where the players were.
	std::string level_name;
	std::unique_ptr<sim::Collision> collision;
	std::unique_ptr<sim::Navigation> navigation;
	std::unique_ptr<sim::Simulation> simulation;

	std::optional<LevelRequest> level_request;
	std::optional<Departure> departure;
	// in the next level, where one is human otherwise
	bool arrives_as_dragon = false;
	std::optional<Creation> creation;
	std::unique_ptr<DialogPlayer> dialog;
	// the player who has begun it and chooses; the others watch
	std::size_t talker = 0;
	// who has chosen a way in the intro at last, for the effects that follow
	std::size_t last_chooser = 0;
	std::vector<std::unique_ptr<DialogPlayer>> remarks;
	// those that have to wait until a scene is over, or a scene that waits for a talk
	std::deque<std::string> next_dialogs;
	// speakers of the dialog that are held
	std::vector<std::size_t> held_characters;
	std::optional<Message> message;
	std::deque<Message> next_messages;
	std::string hint;
	std::string hint_name;
	uint64_t hint_end_tick = 0;
	std::optional<CameraShot> camera_shot;
	uint64_t camera_shot_end_tick = 0;
	std::string camera_shot_text;
	std::set<std::string> known_formulas;
	// from one darkness to the other
	struct Fade
	{
		float start = 0.0f;
		float end = 0.0f;
		uint64_t tick = 0;
		float seconds = 0.0f;
	};
	Fade fade;
	uint64_t shake_end_tick = 0;
	std::string lighting;
	std::map<std::string, bool> lamps;
	uint64_t lamp_version = 0;
	bool can_use_dragon_stone = true;
	std::optional<LevelRequest> dragon_stone_return;
	std::optional<Timer> countdown;
	std::map<std::string, std::string> crews;
	std::vector<std::pair<std::string, std::string>> watchers;
	std::set<std::string> escorts;
	std::vector<ShownPath> shown_paths;
	Staging staging;
	std::map<std::string, DroppedBag> dropped_bags;
	// the areas of traps that a player is in
	std::set<std::string> entered_traps;
	bool has_ended = false;
	// the story hasn't been told yet
	bool has_loaded = false;
	std::set<std::string> choosy_areas;
	// the groups of enemies that can appear, by the zone
	std::unordered_map<std::string, std::vector<world::Encounter>> encounter_zones;
	// by the point
	std::map<std::string, EncounterRecord> encounters;
	// the points in this level whose enemies are here already
	std::unordered_set<std::string> awake_encounters;
	// by player: how much fire or poison hurts, also for a while after leaving it
	struct Burn
	{
		float damage = 0.0f;
		uint64_t end_tick = 0;
		// names its effects, see sim::Condition; may be empty
		std::string look = {};
	};
	std::vector<Burn> burns;
	// by player: until when it can't do anything, and until when that can't happen again
	struct Stun
	{
		uint64_t end_tick = 0;
		uint64_t next_tick = 0;
	};
	std::vector<Stun> stuns;
	bool has_creature = false;
	std::vector<ItemMove> item_moves;
	// of the level, by their number: the lower and the upper end
	std::unordered_map<std::size_t, std::pair<glm::vec3, glm::vec3>> ladders;
	std::map<std::string, std::string> item_links;
	std::map<std::string, std::string> passengers;
	// when it can come again after its death
	uint64_t creature_tick = 0;
	bool cutscene = false;
	// when something last happened in it
	uint64_t cutscene_tick = 0;
	std::vector<std::string> problems;
	std::vector<Sound> sounds;
	std::vector<Hit> hits;
	std::set<std::string> unknown_calls;

	Session& own() { return sessions[acting]; }
	const Session& own() const { return sessions[acting]; }
	rpg::Hero& own_hero() { return heroes[acting]; }
	const rpg::Hero& own_hero() const { return heroes[acting]; }
	const sim::PlayerState& own_state() const { return simulation->get_player(acting); }
	// how effects and sounds call a player: "player", "player/1" and so on
	std::string get_own_name() const { return get_player_name(acting); }

	// of the story
	void call(const std::string& name, Values parameters) override;
	bool query(const std::string& name, std::span<story::Value> parameters) override;
	void add_story_calls();

	void raise(std::string_view event, story::Tuple parameters) { story_machine->raise_event(event, std::move(parameters)); }
	void set_event(const std::string& name, bool value);
	void begin_dialog(const std::string& name);
	void begin_remark(const std::string& name);
	// broken off, or because everything has been said
	void end_dialog(bool is_broken_off);
	void tick_dialogs();
	void perform_actions(DialogPlayer& player);
	void show_dialog_animations();
	DialogPlayer::Flags make_flags(const std::string& dialog_name);
	const std::string& find_character_name(const DialogPlayer& player, const std::string& speaker) const;
	void tick_areas();
	void tick_traps();
	// Somebody sets it off. Nothing happens if it is broken or still busy.
	void trigger_trap(const std::string& name);
	void begin_trap(const std::string& name, int stage);
	void perform(const world::TrapStep& step);
	void tick_timers();
	void handle_reports();
	void handle_blow(const sim::Characters::Report& report);
	void add_blood(const sim::Characters::Report& report);
	void handle_death(const sim::Characters::Report& report);
	// of the acting player
	void tick_hero();
	void tick_hiding();
	// trades or learns, and does nothing else meanwhile
	bool is_busy(std::size_t player) const;
	bool is_everybody_calm(uint32_t ignored_players) const;
	// everything that a player has opened
	void close_windows(std::size_t player);
	// where one of several players stands who arrive together
	glm::vec3 find_place_beside(glm::vec3 position, float yaw, std::size_t number) const;
	void apply_attitudes(std::size_t character, const CharacterRecord& record);
	std::string get_object(sim::CharacterId id) const;
	void loot(std::size_t character);
	// gives it the weapons out of its inventory
	void equip(world::Character& character) const;
	void change_character(const std::string& name, bool CharacterRecord::* what, bool value);
	bool is_in_area(const std::string& area, glm::vec3 position) const;
	void bring_back_characters();
	void align_factions(const std::string& first, const std::string& second, int attitude);
	void end_camera_shot();
	void show_message(Message next);
	void answer_message(uint32_t button);
	// only to the acting player
	void show_own_message(Message next);
	void answer_own_message(uint32_t button);
	// lets the function be called with each player acting
	template<class Function>
	void for_everyone(const Function& function)
	{
		for (std::size_t i = 0; i < heroes.size(); i++)
		{
			const ActingGuard guard(*this, i);
			function();
		}
	}
	// null if this player has never found anything there
	std::vector<rpg::ItemStack>* find_contents(std::size_t player, const std::string& container);
	const std::vector<rpg::ItemStack>* find_contents(std::size_t player, const std::string& container) const;
	// what the story knows is found by everybody at once: keys and the like go to the first player, who has them for the group
	void take_story_items(const std::string& container);
	void drop(std::size_t number);
	void clear_empty_bags();
	std::size_t find_holder(const rpg::ItemStack& stack) const;
	void tick_help();
	// that all players have together
	int count_items(const std::string& prototype) const;
	void get_up(std::size_t player, float health);
	void interact(std::size_t player);
	void use_item(const world::Item& item);

	void set_character_on_stage(const std::string& name, bool is_on_stage);
	void move_character(const std::string& name, const std::string& point);
	// lets it walk there; the story gets the text when it has arrived
	void follow_leader(std::size_t character, const std::string& leader);
	void order_character(const std::string& name, const std::string& point_name, bool runs, const std::string& text);
	// makes the character in the simulation as its record says; it comes into the level if it has to be there
	void update_character(const std::string& name);
	// in the simulation
	std::optional<std::size_t> find_character(const std::string& name) const;
	const world::Point* find_point(const std::string& name) const;
	// those that are known from the beginning
	void reset_markers();
	void add_effect(Effect effect);
	// until it is stopped
	void add_lasting_effect(Effect effect, std::string ending);
	void stop_effects(Effect::Carrier carrier, const std::string& object);
	// that stays with the player
	void add_player_effect(const std::string& name) { add_effect({.name = name, .carrier = Effect::Carrier::Character, .object = get_own_name()}); }
	void discover_markers();
	bool is_here(const std::string& level_directory) const;
	// one that the story knows; the owner is a character, a container or nobody
	void give_item(const std::string& item, const std::string& owner);
	void use_door(const world::Item& door);
	void show_door_marker(const std::string& door);
	// uses up the key for the lock, if the players have it
	bool unlock(const world::Item& item);
	// what the dead have, as an item with contents
	static std::string get_body_id(const std::string& name);
	// what the story gave to a character is found with its body
	void leave_belongings(const std::string& name);
	// returns false if there is no such creature
	bool begin_summoning(const std::string& creature, int creature_level, float seconds, std::size_t max_count = 1);
	void dismiss(const Summon& summon);
	bool transform_enemy(sim::CharacterId enemy, float seconds, const std::string& form_name);
	void tick_magic();
	// whoever strikes or casts is seen again
	void end_hiding();
	void tick_jump_attack(const PlayerInput& input);
	// why the player can't become a dragon now; nullopt if it is possible
	std::optional<std::string> find_dragon_obstacle() const;
	void change_form();
	// fits the hero's values to the form and the level
	void update_dragon();
	bool knows_dragon_skill(std::size_t player) const;
	void use_dragon_skill(const std::string& name, glm::vec3 aim);
	void end_dragon_shield();
	void set_breathing(bool breathes);
	// what is left of the damage of a blow for the hero
	float absorb_damage(float damage);
	float get_dragon_damage(float damage) const;
	// where its fire comes from
	glm::vec3 find_mouth(glm::vec3 aim) const;
	// Lets buildings with that create flyers, while a dragon is near.
	void tick_buildings();
	void update_escorts();
	// the item is a building or its ruin
	bool is_building_visible(const std::string& item_id) const;
	// after something has changed about them
	void update_buildings();
	void destroy_building(const world::Character& building, glm::vec3 position);
	// the name is that of the story, in lower case
	void set_building_on_stage(const std::string& name, bool is_on_stage);
	void tick_dragon(const PlayerInput& input);
	// returns false if nothing has happened
	bool cast_at_enemy(const std::string& name, const world::Skill::Level& learned);
	void use_shrine(const world::Shrine& shrine, glm::vec3 position);
	void go_to(const world::Point& point);
	// at once if nobody has to be asked
	void ask_to_leave(Departure next);
	void answer_departure(bool agrees);
	void tick_departure();
	void open(const world::Item& container);
	void run_command(const PlayerInput::Command& command);
	void consume(std::size_t number);
	// Returns false if it has to be tried again, as something else goes on.
	bool use_skill(std::size_t slot, glm::vec3 aim);
	// at the moment when it works, which some do several times
	void perform_skill(const std::string& name, std::size_t number);
	void begin_hero();
	// with what it has at the beginning
	CharacterRecord& stock_trader(const std::string& name);
	void buy(std::size_t number);
	void sell(std::size_t number);
	// into the bag of the players, or as gold; tells the story
	void receive(rpg::ItemStack stack);
	void lose(const std::string& prototype, int amount);
	void give_experience(int64_t amount);
	void give_reward(const std::string& name, const std::string& quest);
	void show_offer();
	// one bit for each choice
	void take_offer(uint32_t choices);

	// what the story can tell; the names are the original's
	void call_set_global_event(Values parameters);
	void call_clear_global_event(Values parameters);
	void call_launch_timer(Values parameters);
	void call_start_dialog(Values parameters);
	void call_close_dialog(Values parameters);
	void call_character_start_dialog(Values parameters);
	void call_character_set_dialog(Values parameters);
	void call_character_set_script(Values parameters);
	void call_character_set_on_stage(Values parameters);
	void call_character_teleport(Values parameters);
	void call_teleport_and_change_form(Values parameters);
	void call_show_building(Values parameters);
	void call_hide_building(Values parameters);
	void call_character_walk_to_trigger(Values parameters);
	void call_character_run_to_trigger(Values parameters);
	void call_character_move_to_and_talk(Values parameters);
	void call_character_play_animation(Values parameters);
	void call_character_look_at_character(Values parameters);
	void call_character_cancel_orders(Values parameters);
	void call_character_set_walking_speed(Values parameters);
	void call_character_set_running_speed(Values parameters);
	void call_character_set_quest_mark(Values parameters);
	void call_character_dies(Values parameters);
	void call_character_set_can_attack(Values parameters);
	void call_character_set_can_be_hurt(Values parameters);
	void call_character_set_can_die(Values parameters);
	void call_character_set_health(Values parameters);
	void call_create_character(Values parameters);
	void call_create_character_unseen(Values parameters);
	void call_character_make_peace(Values parameters);
	void call_character_equip(Values parameters);
	void call_kill_prototype_in_area(Values parameters);
	void call_character_set_can_be_attacked(Values parameters);
	void call_align_character_to_faction(Values parameters);
	void call_align_character_to_character(Values parameters);
	void call_align_faction_to_faction(Values parameters);
	void call_align_faction_to_character(Values parameters);
	void call_add_quest(Values parameters);
	void call_set_quest_status(Values parameters);
	void call_add_gold(Values parameters);
	void call_add_items(Values parameters);
	void call_open_trade(Values parameters);
	void call_open_training(Values parameters);
	void call_open_alchemy(Values parameters);
	void call_open_enchanting(Values parameters);
	void call_add_formula(Values parameters);
	void call_fade_out(Values parameters);
	void call_fade_in(Values parameters);
	void call_set_lesson_limit(Values parameters);
	void run_workshop_command(const PlayerInput::Command& command);
	// what the enchantments of the hero's things do besides raising values
	void apply_enchantments(const sim::Characters::Report& report);
	void tick_auras();
	// what the creature is called among the characters
	static constexpr const char* creature_name = "Player_NecromancerCreature";
	bool can_call_creature() const;
	void call_creature();
	void add_creature();
	void remove_creature();
	void tick_creature();
	void play_animation(const std::string& item, const std::string& animation);
	// Moves an item and everything that is linked to it or stands on it.
	void move_item(const std::string& item, glm::vec3 way, int depth = 0);
	void tick_item_moves();
	// the item sinks into the ground and is gone then
	void vanish_item(const std::string& name, float seconds);
	void tick_burns();
	// lets enemies appear near the players
	void tick_encounters();
	void tick_watchers();
	void steal_from(const std::string& owner);
	// tells the story what the hero wears now, but didn't before
	// rolls what is in a container if nobody has looked into it yet
	ItemRecord& fill_container(const world::Item& container);
	void destroy_container(const std::string& id);
	void place_breakables();
	// whether something destroyed has left something, and the dust has settled
	bool has_remains(std::size_t player, const world::Item& item) const;
	void tell_equipment(const std::map<std::string, rpg::ItemStack>& before);
	// behind the player or at the sides, if there is room
	glm::vec3 find_unseen_place(float distance, float radius) const;
	void call_launch_countdown(Values parameters);
	void call_stop_countdown(Values parameters);
	void call_building_move(Values parameters);
	void call_building_link(Values parameters);
	void call_building_unlink(Values parameters);
	void call_building_join(Values parameters);
	void call_building_leave(Values parameters);
	void call_show_path(Values parameters);
	void call_game_over(Values parameters);
	void call_shut_down(Values parameters);
	void call_watch_for(Values parameters);
	void call_stop_watching(Values parameters);
	void call_use_item_in_world(Values parameters);
	void call_character_come_unseen(Values parameters);
	void call_character_look_at_point(Values parameters);
	void call_take_off(Values parameters);
	void call_set_mana(Values parameters);
	void begin_encounter(const std::string& point);
	// others come instead of those that there were
	void repeat_encounter(const std::string& point);
	// The enemy with such a name, if it is one of an encounter: "encounter/<point>/<round>/<number>".
	std::optional<world::Character> make_encounter_enemy(const std::string& name) const;
	// see paths.cpp; for the acting player
	void choose_path(rpg::Path path);
	// for those who play without having seen the intro
	void finish_path();
	// whether it is a skill or an item that the story would give to the only hero that it knows
	static bool is_gift_of_path(const std::string& name);
	std::vector<std::string> list_encounter_enemies(const std::string& point) const;
	// a free place next to others of a group, whose numbers begin with 1
	glm::vec3 find_place_around(glm::vec3 middle, float radius, int number, const std::string& group) const;
	// see copies.cpp; all names are in lower case
	static bool is_copy(const std::string& name);
	// that of the original
	static std::string get_first_name(const std::string& name);
	bool is_usual_enemy(const world::Character& character) const;
	std::optional<world::Character> make_copy(const std::string& name) const;
	// whether there are as many players
	bool is_copy_needed(const std::string& name) const;
	// how many of them there are in the level, with the original and the dead ones; 1 for all others
	int count_copies(const std::string& name) const;
	void add_copies();
	void strengthen_enemies();
	// nobody is weaker than the strongest hero
	void fit_levels();
	// Whether it is there again when the players come back, although they have killed it: nobody whom the story knows by name.
	bool comes_back(const world::Character& character) const;
	void revive_enemies(const world::Level& new_level);
	void call_prevent_encounter(Values parameters);
	void call_repeat_encounter(Values parameters);
	void afflict_player(std::size_t player, const sim::Condition& condition);
	bool is_stunned(std::size_t player) const { return player < stuns.size() && stuns[player].end_tick > tick_count; }
	void switch_weapons();
	void call_character_move_to(Values parameters);
	void call_character_follow(Values parameters);
	void call_character_look_along(Values parameters);
	void call_character_set_fixed(Values parameters);
	void call_character_apply_damage(Values parameters);
	void call_add_dragon_points(Values parameters);
	void call_set_skill_cap(Values parameters);
	void call_item_vanish(Values parameters);
	void call_camera_shake(Values parameters);
	void call_switch_lamp(Values parameters);
	void call_upgrade_platform(Values parameters);
	void call_enable_dragon_stone(Values parameters);
	void call_use_own_item(Values parameters);
	void set_scenery_visible(const std::string& name, bool is_visible);
	// leads to the Battle Tower, and from there back again
	void use_dragon_stone();
	void call_set_lighting(Values parameters);
	void call_area_set_choosy(Values parameters);
	// puts everything solid where it was moved to earlier
	void restore_item_places();
	void set_door_open(const std::string& item, bool is_open);
	void climb(const world::Item& ladder);
	// both ends of a ladder; none if it has no shape
	std::optional<std::pair<glm::vec3, glm::vec3>> measure_ladder(const world::Item& ladder) const;
	void call_item_play_animation(Values parameters);
	void call_item_link(Values parameters);
	void call_item_link_to_character(Values parameters);
	void call_platform_move_smoothly(Values parameters);
	void move_platform(Values parameters, bool is_smooth);
	void call_open_necromancy(Values parameters);
	void call_generate_treasure(Values parameters);
	void call_clear_inventory(Values parameters);
	void call_add_opinion(Values parameters);
	void call_remove_items(Values parameters);
	void call_add_experience(Values parameters);
	void call_set_skill_level(Values parameters);
	void change_stat(int rpg::Stats::* stat, int value);
	void call_add_stat_points(Values parameters);
	void call_add_skill_points(Values parameters);
	void call_set_vitality(Values parameters);
	void call_set_strength(Values parameters);
	void call_set_dexterity(Values parameters);
	void call_set_intelligence(Values parameters);
	void call_set_spirit(Values parameters);
	void call_register_trigger(Values parameters);
	void call_unregister_trigger(Values parameters);
	void call_item_set_on_stage(Values parameters);
	void call_item_lock(Values parameters);
	void call_item_unlock(Values parameters);
	void call_item_set_lock(Values parameters);
	void call_item_set_open(Values parameters);
	void call_item_set_can_interact(Values parameters);
	void call_item_move_to(Values parameters);
	void call_item_move_to_world(Values parameters);
	void call_scenery_set_on_stage(Values parameters);
	void call_scenery_set_off_stage(Values parameters);
	void call_show_message(Values parameters);
	void call_close_message(Values parameters);
	void call_set_subtitle(Values parameters);
	void call_play_video(Values parameters);
	void call_open_illusionist(Values parameters);
	void call_create_hero(Values parameters);
	void call_add_first_experience(Values parameters);
	void call_add_first_skill_points(Values parameters);
	void request_creation(Creation kind);
	void call_camera_shot(Values parameters);
	void call_camera_shot_stop(Values parameters);
	void call_platform_move(Values parameters);
	void call_cutscene_start(Values parameters);
	void call_cutscene_stop(Values parameters);
	void call_autosave(Values) { wants_autosave = true; }
	void call_nothing(Values) {}
	void call_clear_notice(Values)
	{
		for (Session& session : sessions) session.notice.clear();
	}
	void add_sound(Sound sound);
	// one of an item, everywhere or at its place
	void add_item_sound(const std::string& prototype, std::string_view what, const std::string& item = {});
	void call_sound(Values parameters);
	void call_character_sound(Values parameters);
	void call_item_sound(Values parameters);
	void call_load_sound_bank(Values parameters);
	void call_show_marker(Values parameters);
	void call_allow_dragon(Values parameters);
	void call_change_form(Values parameters);
	void call_set_dragon_zone(Values parameters);
	void call_set_shrine_active(Values parameters);
	void call_set_shrine_known(Values parameters);
	void call_character_effect(Values parameters);
	void call_character_stop_effect(Values parameters);
	void call_trigger_effect(Values parameters);
	void call_trigger_stop_effect(Values parameters);
	void call_item_effect(Values parameters);
	void call_item_stop_effect(Values parameters);
	void call_hide_marker(Values parameters);
	void call_show_door_marker(Values parameters);
	void call_forget_markers(Values parameters);
	void call_unload_sound_bank(Values parameters);
	void call_stop_sound_point(Values parameters);
	void call_pain_start(Values parameters);
	void call_pain_stop(Values parameters);
	void call_dragon_slow(Values parameters);
	void call_creature_bonus(Values parameters);
	void call_character_light(Values parameters);
	void call_light_add(Values parameters);
	void call_light_remove(Values parameters);
	void call_start_sound_point(Values parameters);
	void call_trap_run(Values parameters);
	void call_trap_set(Values parameters);
};
} // namespace game
