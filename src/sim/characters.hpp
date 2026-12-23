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
#include <vector>

#include <glm/glm.hpp>

#include "sim/collision.hpp"
#include "sim/navigation.hpp"
#include "rpg/random.hpp"
#include "sim/script_host.hpp"
#include "world/characters.hpp"
#include "world/items.hpp"
#include "world/triggers.hpp"

namespace sim
{
// Players and all others have a number by which the scripts know them. Those of the players come first.
using CharacterId = int;
constexpr CharacterId no_character = -1;
constexpr CharacterId first_character_id = 16;

// how long the animations of a character take in seconds, by their names in lower case
using AnimationTimes = std::unordered_map<std::string, float>;

// everything about a character that others can see
struct CharacterState
{
	// of the feet, in meters
	glm::vec3 position{0.0f};
	// that it looks in; 0 is along the second axis, and it grows to the right
	float yaw = 0.0f;
	// in meters per second
	float speed = 0.0f;
	// that it was told to play, in lower case; empty if it only stands or walks
	std::string animation;
	uint64_t animation_tick = 0;
	// otherwise, it isn't there for anybody
	bool is_on_stage = true;
	// whether it does anything; it sleeps while no player is near
	bool is_awake = false;
	bool is_dead = false;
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
			Event
		};

		Kind kind = Kind::OrderDone;
		std::size_t character = 0;
		std::string text;
		bool value = false;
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
	void cancel_orders(std::size_t character);
	// since the last call
	std::vector<Report> take_reports();
	const world::Character& get_source(std::size_t character) const;
	const CharacterState& get_state(std::size_t character) const;
	// The positions of the players' feet, by their numbers. Has to be called once for every tick.
	void tick(uint64_t tick_count, std::span<const glm::vec3> players);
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
	struct Follow
	{
		CharacterId target = no_character;
		// stops there
		float min_distance = 0.0f;
		// from there on it runs
		float max_distance = 0.0f;
		float abandon_distance = 0.0f;
		std::vector<glm::vec3> corners;
		std::size_t next_corner = 0;
		uint64_t next_search_tick = 0;
	};
	// What a script told a character to do. The script goes on when it is over.
	struct Action
	{
		std::variant<Wait, Walk, Turn, Animate, Follow> task;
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

	struct Character
	{
		world::Character source;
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
		// until then, it does nothing after its script has ended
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
	std::vector<glm::vec3> players;
	// whose script is running
	CharacterId current = no_character;
	// refers to the others
	ScriptHost scripts;

	using Arguments = std::span<const ScriptValue>;

	void add_functions();
	void add_variable_functions();
	void add_movement_functions();
	void add_question_functions();
	Character& get_current() { return characters.at(std::size_t(current - first_character_id)); }
	Character* find(CharacterId id);
	float get_animation_time(const Character& character, const std::string& animation) const;
	Action make_walk(std::vector<glm::vec3> destinations, float tolerance, double seconds, bool runs) const;
	std::optional<glm::vec3> find_position(CharacterId id);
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
	// one tick towards a place
	void step(Character& character, glm::vec3 destination, float speed);
	void put_on_ground(Character& character, float max_height, float max_depth) const;
};
} // namespace sim
