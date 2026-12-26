#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <variant>
#include <utility>
#include <vector>

#include <glm/glm.hpp>

#include "sim/collision.hpp"
#include "sim/navigation.hpp"
#include "rpg/combat.hpp"
#include "rpg/random.hpp"
#include "sim/animation_facts.hpp"
#include "sim/script_host.hpp"
#include "world/characters.hpp"
#include "world/factions.hpp"
#include "world/items.hpp"
#include "world/triggers.hpp"

namespace sim
{
// Players and all others have a number by which the scripts know them. Those of the players come first.
using CharacterId = int;
constexpr CharacterId no_character = -1;
constexpr CharacterId first_character_id = 16;

// everything about a character that others can see
struct CharacterState
{
	// of the feet, in meters
	glm::vec3 position{0.0f};
	// that it looks in; 0 is along the second axis, and it grows to the right
	float yaw = 0.0f;
	// of the weapon of a building, whose yaw is that as well
	float pitch = 0.0f;
	// in meters per second
	float speed = 0.0f;
	// that it was told to play, in lower case; empty if it only stands or walks
	std::string animation;
	uint64_t animation_tick = 0;
	// otherwise, it isn't there for anybody
	bool is_on_stage = true;
	// whether it does anything; it sleeps while no player is near
	bool is_awake = false;
	// Then its animation stays at the end.
	bool is_dead = false;
	bool is_fighting = false;
	float health = 1.0f;
	float max_health = 1.0f;
};

// what is saved about a character
struct CharacterMemory
{
	glm::vec3 position{0.0f};
	float yaw = 0.0f;
	// as a part of the whole
	float health = 1.0f;
	bool is_dead = false;
	// where its script lets it return to
	std::optional<glm::vec3> start_position;
};

// what the characters have to know about a player
struct PlayerBody
{
	// of the feet
	glm::vec3 position{0.0f};
	float yaw = 0.0f;
	bool can_be_attacked = true;
	// those on the ground don't fight with it
	bool is_dragon = false;
	// everything misses it
	bool evades = false;
};

// something bad that lasts for a while
struct Condition
{
	enum class Kind
	{
		// can't do anything
		Stunned,
		// loses health; the value is how much in a second
		Burning,
		// runs away
		Afraid,
		// has less damage and armor; the value is how much less
		Weak
	};

	Kind kind = Kind::Stunned;
	float seconds = 0.0f;
	float value = 0.0f;
	// in percent
	float chance = 100.0f;
	// Names its effects: "Burning" is for "Burning_Impact", "Burning_Active" and "Burning_Ending". May be empty.
	std::string look;
};

// what a blow, an arrow or a spell does to somebody
struct Impact
{
	rpg::DamageKind kind = rpg::DamageKind::Melee;
	// a factor for the damage of the attacker's weapon, and what comes on top of that
	float strength = 1.0f;
	float extra_damage = 0.0f;
	std::optional<Condition> condition;
	// in percent
	float knockdown_chance = 0.0f;
	// whoever has less than this part of its health left dies at once
	float deadly_part = 0.0f;
	// Of what flies: the names of effects, on the way and where it ends. May be empty.
	std::string flight_look;
	std::string end_look;
};

// something short that is only there to be seen
struct Effect
{
	std::string name;
	glm::vec3 position{0.0f};
	float yaw = 0.0f;
	// it stays with whoever that is; the position doesn't count then
	CharacterId carrier = no_character;
	// where a beam ends
	std::optional<glm::vec3> end;
};

// an arrow or a spell on its way
struct Projectile
{
	glm::vec3 position{0.0f};
	// in meters per second
	glm::vec3 velocity{0.0f};
	CharacterId owner = no_character;
	Impact impact;
	// everybody that near is hit as well
	float explosion_radius = 0.0f;
	// that it turns to; may be nobody
	CharacterId target = no_character;
	// Nobody has shot it: it only hits players, who lose the extra damage.
	bool is_trap = false;
	uint64_t end_tick = 0;
	// different for all of them
	uint64_t number = 0;
};

// something in the level that players can smash
struct Breakable
{
	std::string name;
	glm::vec3 middle{0.0f};
	float radius = 0.0f;
};

// a place that does something to all enemies of its owner
struct Zone
{
	glm::vec3 position{0.0f};
	float radius = 0.0f;
	CharacterId owner = no_character;
	Condition condition;
	uint64_t end_tick = 0;
	uint64_t number = 0;
};

// The characters of a level that no player controls. Scripts tell them what to do.
class Characters
{
public:
	struct Setup
	{
		std::string level_directory;
		std::vector<world::Character> characters;
		// by the file of the model; it and its results may be null
		std::function<std::shared_ptr<const AnimationTimes>(const std::string&)> get_animation_times;
		// by their names in lower case, like the paths; those of other levels are ignored
		std::unordered_map<std::string, world::Point> points;
		std::unordered_map<std::string, world::Path> paths;
		std::function<std::optional<std::string>(const std::string&)> read_script;
		world::Factions factions;
		uint64_t seed = 0;
	};

	// The collision and the navigation have to outlive it. Throws a std::runtime_error if the scripts can't be used at all.
	Characters(const Collision& collision, Navigation& navigation, Setup setup);
	~Characters();
	Characters(const Characters&) = delete;
	Characters& operator=(const Characters&) = delete;

	// what happened to a character that the game has to know about
	struct Report
	{
		enum class Kind
		{
			// it has done what it was told; the text is that of the order
			OrderDone,
			// its script begins a dialog, whose name is the text
			Dialog,
			// its script tells the story about something, whose name is the text
			Event,
			// somebody was hit; the game takes the health of players away
			Blow,
			// a character has died; the attacker may be nobody
			Death,
			// somebody has healed a player; the damage of the blow is the part of all health
			Healing,
			// a player has smashed something, whose name is the text
			Break,
			// something bad has happened to a player that lasts for a while; the game looks after it
			Condition
		};

		Kind kind = Kind::OrderDone;
		std::size_t character = 0;
		std::string text;
		bool value = false;
		CharacterId victim = no_character;
		CharacterId attacker = no_character;
		rpg::Blow blow;
		std::optional<sim::Condition> condition = {};
	};

	std::size_t get_count() const { return characters.size(); }
	// comes in while the game is running; returns its index, which stays the same
	std::size_t add(world::Character character);
	// by the name, whose case doesn't matter
	std::optional<std::size_t> find_index(const std::string& name) const;
	static CharacterId to_id(std::size_t character) { return first_character_id + CharacterId(character); }
	void set_on_stage(std::size_t character, bool is_on_stage);
	// It begins from the start. A script that doesn't exist means that it stands still.
	void set_script(std::size_t character, const std::string& script);
	void teleport(std::size_t character, glm::vec3 position, std::optional<float> yaw);
	// moves it as it is, also in the air
	void shift(std::size_t character, glm::vec3 way);
	// whether nothing is between it and the target, which has to be close enough
	bool can_see(std::size_t character, CharacterId target) const;
	void set_speeds(std::size_t character, std::optional<float> walking_speed, std::optional<float> running_speed);
	// While it is held, its script waits. Whoever holds it can let it look somewhere and play animations.
	void hold(std::size_t character, bool is_held);
	void look_at(std::size_t character, glm::vec3 position);
	// where it looks as soon as it has turned
	float get_wanted_yaw(std::size_t character) const;
	// in lower case; empty for none
	void show_animation(std::size_t character, const std::string& animation);
	// Orders come before the script, which goes on afterwards. The text is reported when they are done.
	void order_walk(std::size_t character, glm::vec3 destination, bool runs, const std::string& text);
	void order_animation(std::size_t character, const std::string& animation, const std::string& text);
	// goes to somebody and stops in front of them
	void order_approach(std::size_t character, CharacterId target, const std::string& text);
	// stays near somebody until something else is ordered
	void order_follow(std::size_t character, CharacterId target, float min_distance, float max_distance, float abandon_distance);
	void order_turn(std::size_t character, float yaw);
	// can't be pushed then
	void set_fixed(std::size_t character, bool is_fixed);
	void cancel_orders(std::size_t character);
	// besides turning around
	bool has_order(std::size_t character) const;
	// Makes it as strong as others of this level, or as it is by itself if that is more. It keeps the part of its health.
	void set_min_level(std::size_t character, int level);
	// it can take so many times more
	void set_strength(std::size_t character, float strength) { characters.at(character).strength = strength; }
	// since the last call
	std::vector<Report> take_reports();
	std::vector<Effect> take_effects() { return std::exchange(effects, {}); }
	const world::Character& get_source(std::size_t character) const;
	const CharacterState& get_state(std::size_t character) const;
	// The players by their numbers. Has to be called once for every tick.
	void tick(uint64_t tick_count, std::span<const PlayerBody> players);
	void set_factions(world::Factions factions);
	// what a character thinks of a group, or of a single one, whatever its own group thinks
	void set_attitude(std::size_t character, const std::string& faction, int attitude);
	void set_attitude(std::size_t character, CharacterId other, int attitude);
	// what everybody of a group thinks of it
	void set_opinion(std::size_t character, const std::string& faction, int attitude);
	void set_can_attack(std::size_t character, bool can_attack);
	// whether it is on the side of the players and has their enemies
	void set_summoned(std::size_t character, bool is_summoned);
	// it goes back to where it was, if it is in a fight
	void stop_fight(std::size_t character);
	void set_can_be_attacked(std::size_t character, bool can_be_attacked);
	// others may still fight with it
	void set_can_be_hurt(std::size_t character, bool can_be_hurt);
	// otherwise, a bit of its health is always left
	void set_can_die(std::size_t character, bool can_die);
	// as a part of the whole, from 0 to 1; it doesn't die of it
	void set_health(std::size_t character, float part);
	// with everything that the player wears
	void set_player_fighter(std::size_t player, const rpg::Fighter& fighter);
	// whether they would fight if they saw each other
	bool are_enemies(CharacterId first, CharacterId second) const;
	bool is_alive(CharacterId id) const;
	// It fights for the players: they have called it, or it is charmed.
	bool serves_players(CharacterId id) const;
	// Only so many at the same time; the one whose time ends first is free then.
	void charm(CharacterId victim, float seconds, std::size_t max_count);
	// the one that is nearest to this direction, or nobody
	CharacterId find_aimed_enemy(CharacterId attacker, glm::vec3 direction, float max_angle, float max_distance) const;
	// The enemy that a player who looks there means: everything that is shot flies to it. Nobody has to aim exactly.
	CharacterId find_focus(CharacterId attacker, glm::vec3 direction) const;
	// all of the level, instead of the earlier ones
	void set_breakables(std::vector<Breakable> new_breakables) { breakables = std::move(new_breakables); }
	// whether a dead one has stopped to move
	bool is_at_rest(std::size_t character) const;
	bool can_be_shot(CharacterId id) const { return id != no_character && find(id) && can_be_target(id); }
	// Hits all enemies in front of the attacker, or around it. Returns how many.
	std::size_t strike(CharacterId attacker, float reach, const Impact& impact, bool is_all_around = false);
	std::size_t strike(CharacterId attacker, float reach, float strength) { return strike(attacker, reach, Impact{.strength = strength}); }
	void hit(CharacterId attacker, CharacterId victim, const Impact& impact);
	void add_condition(CharacterId attacker, CharacterId victim, const Condition& condition);
	// a place that does something to all enemies in it
	void add_zone(CharacterId owner, float radius, float seconds, const Condition& condition);
	// that can be hit; the nearest ones first
	std::vector<CharacterId> find_enemies(CharacterId of, float max_distance) const;
	std::optional<glm::vec3> find_middle(CharacterId id) const;
	bool has_condition(std::size_t character, Condition::Kind kind) const;
	// the names of its conditions for effects
	std::vector<std::string> get_looks(std::size_t character) const;
	// The way to the middle of the enemy that is nearest to this direction. The angle is how much it may be to the side.
	std::optional<glm::vec3> find_aim(CharacterId attacker, glm::vec3 direction, float max_angle, float max_distance) const;
	void shoot(CharacterId attacker, glm::vec3 direction, const Impact& impact, float explosion_radius = 0.0f, CharacterId target = no_character);
	// towards somebody, whom it follows; along the direction if that is nobody
	void shoot_at(CharacterId attacker, CharacterId target, glm::vec3 direction, const Impact& impact, float explosion_radius = 0.0f);
	// from any place, as fast as that in meters per second
	void shoot_from(CharacterId attacker, glm::vec3 start, glm::vec3 direction, float speed, const Impact& impact, float explosion_radius, CharacterId target = no_character);
	// from something that is a part of the level
	void shoot_trap(glm::vec3 start, glm::vec3 direction, float speed, float damage, const std::string& flight_look, const std::string& end_look);
	const rpg::Fighter* find_fighter(CharacterId id) const;
	void kill(std::size_t character, CharacterId attacker);
	CharacterMemory remember(std::size_t character) const;
	// nobody is told if it is dead
	void restore(std::size_t character, const CharacterMemory& memory);
	const std::vector<Projectile>& get_projectiles() const { return projectiles; }
	const std::vector<Zone>& get_zones() const { return zones; }
	// Tells all scripts that asked for it. Their functions for it are named "Event<name>_True" and "Event<name>_False".
	void raise_event(const std::string& name, bool value);
	// what went wrong in scripts since the last call
	std::vector<std::string> take_problems() { return scripts.take_problems(); }
	// Whether a script can be run at all. The problems get what is wrong.
	bool check_script(const std::string& file) { return scripts.has_function(file, "BehaveNormal"); }

private:
	struct Wait
	{
	};
	struct Walk
	{
		// where to go one after the other
		std::vector<glm::vec3> destinations;
		std::size_t next_destination = 0;
		std::vector<glm::vec3> corners;
		std::size_t next_corner = 0;
		// how close is close enough
		float tolerance = 0.0f;
		bool runs = false;
	};
	struct Turn
	{
		float yaw = 0.0f;
	};
	struct Animate
	{
	};
	// the way to somebody who moves
	struct Chase
	{
		std::vector<glm::vec3> corners;
		std::size_t next_corner = 0;
		uint64_t next_search_tick = 0;
	};
	struct Follow
	{
		CharacterId target = no_character;
		// stops there
		float min_distance = 0.0f;
		// from there on it runs
		float max_distance = 0.0f;
		float abandon_distance = 0.0f;
		// whether it is done when it is there
		bool ends = false;
		Chase chase;
	};
	// goes there until nothing is in between
	struct SeekSight
	{
		CharacterId target = no_character;
		Chase chase;
	};
	struct Attack
	{
		enum class Kind
		{
			Melee,
			Shot,
			Spell,
			Healing,
			// one that does nothing yet
			Gesture
		};

		CharacterId target = no_character;
		Kind kind = Kind::Melee;
		// may begin to strike while it still runs
		bool runs_in = false;
		float strength = 1.0f;
		// of Spell, in lower case
		std::string spell;
		std::optional<world::SkillPower> power;
		Chase chase;
		// once it is close enough
		bool has_begun = false;
		uint64_t start_tick = 0;
		AnimationFacts facts;
		std::size_t next_blow = 0;
	};
	// What a script told a character to do. The script goes on when it is over.
	struct Action
	{
		std::variant<Wait, Walk, Turn, Animate, Follow, SeekSight, Attack> task;
		// then it is over at the latest
		uint64_t end_tick = 0;
	};

	struct Variable
	{
		CharacterId owner = no_character;
		std::string name;
		std::vector<ScriptValue> values;
		bool is_used = true;
	};

	struct Order
	{
		Action action;
		std::string text;
	};

	struct Path
	{
		std::string name;
		std::size_t node = 0;
	};

	enum class Mood
	{
		Calm,
		Fighting,
		// back to where it was before
		Returning
	};

	struct Character
	{
		world::Character source;
		rpg::Fighter fighter;
		// at its own level
		world::CombatValues own_combat;
		std::size_t faction = 0;
		Mood mood = Mood::Calm;
		CharacterId enemy = no_character;
		uint64_t enemy_tick = 0;
		// whether it is its turn to attack, as there isn't room for everybody
		bool is_primary = false;
		bool can_attack = true;
		bool can_be_attacked = true;
		bool can_be_hurt = true;
		bool can_die = true;
		// its script has no functions for it
		bool is_peaceful = false;
		// its mood has changed, so something else has to run
		bool needs_new_run = false;
		std::unordered_map<std::string, int> faction_attitudes;
		// what groups think of it, instead of what they think of its group
		std::unordered_map<std::string, int> faction_opinions;
		std::unordered_map<CharacterId, int> character_attitudes;
		// while it reels from a blow
		uint64_t stagger_end_tick = 0;
		uint64_t next_stagger_tick = 0;
		struct ActiveCondition
		{
			Condition condition;
			CharacterId from = no_character;
			uint64_t end_tick = 0;
		};
		std::vector<ActiveCondition> conditions;
		// called by a player
		bool is_summoned = false;
		// until then, it serves the players; 0 if it isn't charmed
		uint64_t charm_end_tick = 0;
		std::shared_ptr<const AnimationTimes> animation_times;
		CharacterState state;
		float running_speed = 0.0f;
		bool is_initialized = false;
		// acts even if no player is near
		bool is_always_awake = false;
		std::unique_ptr<ScriptRun> run;
		// it is the function for when nothing special happens
		bool is_usual_run = false;
		std::optional<Action> action;
		std::optional<Order> order;
		bool is_held = false;
		// where it turns while it is held
		std::optional<float> held_yaw;
		// All damage is divided by it, see set_strength(). So its health stays what it is, whoever plays along.
		float strength = 1.0f;
		// until then, it does nothing after its script has ended
		// of a building
	uint64_t next_search_tick = 0;
	uint64_t rest_tick = 0;
		bool has_failed = false;
		// events that it wants to know about, and the functions that are still to be called for them
		std::vector<std::string> wanted_events;
		std::vector<std::string> pending_events;
		bool is_handling_event = false;
		bool has_handled_event = false;
		// the last one that it was on
		std::optional<Path> path;
	};

	const Collision& collision;
	Navigation& navigation;
	std::string level_directory;
	std::unordered_map<std::string, world::Point> points;
	std::unordered_map<std::string, world::Path> paths;
	std::vector<Character> characters;
	std::unordered_map<std::string, CharacterId> ids;
	std::vector<Report> reports;
	std::function<std::shared_ptr<const AnimationTimes>(const std::string&)> get_animation_times;
	std::vector<Variable> variables;
	std::unordered_map<std::string, std::size_t> variable_indices;
	rpg::Random random;
	uint64_t tick_count = 0;
	std::vector<PlayerBody> players;
	std::vector<rpg::Fighter> player_fighters;
	std::vector<Projectile> projectiles;
	std::vector<Breakable> breakables;
	std::vector<Effect> effects;
	// of projectiles and zones
	uint64_t next_number = 1;
	std::vector<Zone> zones;
	world::Factions factions;
	// The first one is that of the players. What they think of each other is only worked out once.
	std::vector<std::string> faction_names;
	std::vector<std::vector<int>> faction_attitudes;
	// whose script is running
	CharacterId current = no_character;
	// refers to the others
	ScriptHost scripts;

	using Arguments = std::span<const ScriptValue>;

	void add_functions();
	void add_variable_functions();
	void add_movement_functions();
	void add_question_functions();
	void add_fight_functions();
	Character& get_current() { return characters.at(std::size_t(current - first_character_id)); }
	Character* find(CharacterId id);
	const Character* find(CharacterId id) const;
	float get_animation_time(const Character& character, const std::string& animation) const;
	Action make_walk(std::vector<glm::vec3> destinations, float tolerance, double seconds, bool runs) const;
	std::optional<glm::vec3> find_position(CharacterId id) const;
	const world::Point* find_point(const std::string& name) const;
	CharacterId find_nearest_player(glm::vec3 position) const;
	uint64_t get_tick_in(double seconds) const;

	ScriptHost::Result begin(Action action);
	// for a moment, instead of something that isn't possible: the scripts ask for things that the game doesn't have
	ScriptHost::Result rest();
	ScriptHost::Result begin_walk(std::vector<glm::vec3> destinations, float tolerance, double seconds, bool runs);
	ScriptHost::Result begin_turn(glm::vec3 position);
	ScriptHost::Result begin_path(const std::string& name, std::size_t first, std::size_t last, double seconds);
	bool should_be_awake(const Character& character) const;
	void run_script(Character& character);
	// each returns whether it is over
	bool act(Character& character, Action& action);
	bool act(Character& character, Walk& walk);
	bool act(Character& character, const Turn& turn);
	bool act(Character& character, Follow& follow);
	bool act(Character& character, SeekSight& seek);
	bool act(Character& character, Attack& attack, uint64_t& end_tick);
	void chase(Character& character, Chase& chase, glm::vec3 target, float speed);

	// fights, in fights.cpp
	std::size_t get_faction_index(const std::string& name);
	int get_attitude(CharacterId first, CharacterId second) const;
	void remember_attitudes();
	bool is_dragon(CharacterId id) const { return id >= 0 && std::size_t(id) < players.size() && players[std::size_t(id)].is_dragon; }
	float get_radius(CharacterId id) const;
	float get_height(CharacterId id) const;
	float find_yaw(CharacterId id) const;
	bool evades(CharacterId id) const { return id >= 0 && std::size_t(id) < players.size() && players[std::size_t(id)].evades; }
	bool can_be_target(CharacterId id) const;
	bool can_see(const Character& character, CharacterId other) const;
	CharacterId find_enemy(const Character& character) const;
	bool has_room(const Character& character, CharacterId enemy) const;
	void think(Character& character);
	void begin_fight(Character& character, CharacterId enemy);
	void end_fight(Character& character);
	// with the ending for its weapon; empty if it has none
	std::string find_attack(const Character& character, Attack::Kind kind, bool runs_in, uint32_t choice) const;
	std::string find_variant(const Character& character, const std::string& name) const;
	void begin_attack(Character& character, Attack& attack, const std::string& animation, uint64_t& end_tick);
	// what somebody throws or shoots
	// how much more damage it does than at its own level, for what isn't part of its values
	static float get_growth(const Character& character) { return float(character.source.combat.level + 4) / float(character.own_combat.level + 4); }
	static Impact make_shot(const Character& character, const Attack& attack);
	void launch(Projectile projectile, glm::vec3 direction);
	void stagger(Character& character, const std::string& animation);
	void tick_conditions(Character& character);
	void tick_zones();
	// returns whether it can't do anything else now
	bool suffer(Character& character);
	void move_forwards(Character& character, float distance);
	void keep_apart(Character& character);
	void tick_projectiles();
	void reel(Character& character);
	// one tick towards a place
	void step(Character& character, glm::vec3 destination, float speed);
	// how far it still has to go; only who flies cares about the height
	static float get_distance(const Character& character, glm::vec3 destination);
	// The way around what stands in the way of somebody who flies, as long as the given one.
	glm::vec3 find_free_way(const Character& character, glm::vec3 way, float speed) const;
	// how far somebody who flies gets in a direction of length 1
	float find_free_distance(const Character& character, glm::vec3 direction, float max_distance) const;
	// Those who fly go to one of several places at random, the first one that nothing is in front of.
	ScriptHost::Result begin_flight(const std::function<glm::vec3()>& choose_place, double seconds, bool runs);
	// what is dead doesn't stay in the air
	void fall(Character& character) const;
	// what towers do instead of running a script
	void tick_building(Character& character);
	// where somebody looks from, and what others have to see of it; buildings are in their own way
	glm::vec3 find_eyes(CharacterId id) const;
	// whether it can do something against this enemy at all
	bool can_reach(const Character& character, CharacterId enemy) const;
	// smashes everything there, if a player does it
	bool smash(CharacterId attacker, const std::function<bool(const Breakable&)>& is_hit);
	void shoot_flight_weapon(const Character& character, glm::vec3 start, glm::vec3 aim, const Impact& impact);
	void put_on_ground(Character& character, float max_height, float max_depth) const;
};
} // namespace sim
