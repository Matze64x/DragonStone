#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <glm/glm.hpp>

#include "sim/characters.hpp"
#include "sim/collision.hpp"
#include "sim/time.hpp"

namespace sim
{
// What a player wants to do during a tick. It is all that a player's machine has to send to the one that runs the game.
struct PlayerInput
{
	// where to go in the world, at most of length 1
	glm::vec2 direction{0.0f};
	bool walks = false;
	bool jumps = false;
	// as long as it is true, one blow follows another
	bool attacks = false;
	// up or down, from -1 to 1; only for dragons
	float climb = 0.0f;
	// where to aim; the direction that the character looks in if it is 0
	glm::vec3 aim{0.0f};
};

// what a player fights with
struct PlayerWeapon
{
	// the ending of its animations, such as "1h"
	std::string name = "ua";
	// may be null
	std::shared_ptr<const AnimationTimes> animation_times;
	bool shoots = false;
	// beyond the body, in meters
	float reach = 1.0f;
};

// Everything about a player that changes, so that it can be saved or sent.
struct PlayerState
{
	// of the feet, in meters
	glm::vec3 position{0.0f};
	glm::vec3 velocity{0.0f};
	// that the character looks in; 0 is along the second axis, and it grows to the right
	float yaw = 0.0f;
	bool is_on_ground = false;
	// it can't fight then
	bool is_swimming = false;
	// it flies, and everybody on the ground is too small for it
	bool is_dragon = false;
	// how long it has been in the air
	float air_seconds = 0.0f;
	// the last place where it stood firmly
	glm::vec3 safe_position{0.0f};
	bool is_dead = false;
	// that is played for a blow or death, in lower case; empty for none
	std::string animation;
	uint64_t animation_tick = 0;
	// which blow of the chain is next
	uint32_t next_blow = 0;
	// the weapon is in the hands until then
	uint64_t fight_end_tick = 0;
};

// What happens in a level. It only depends on the inputs, not on what is shown or how fast.
class Simulation
{
public:
	// the collision has to outlive it
	explicit Simulation(Collision& collision);
	~Simulation();
	Simulation(const Simulation&) = delete;
	Simulation& operator=(const Simulation&) = delete;

	// returns the number of the player for the other functions
	std::size_t add_player(glm::vec3 position, float yaw);
	// replaces those that were there; may be null
	void set_characters(std::unique_ptr<Characters> characters);
	// null if there are none
	Characters* get_characters() { return characters.get(); }
	std::size_t get_player_count() const { return players.size(); }
	const PlayerState& get_player(std::size_t player) const;
	// Goes on from what another simulation of the same level has, to find out where a player will be soon. Blows and rolls aren't taken along.
	void set_state(std::size_t player, const PlayerState& state);
	void turn_player(std::size_t player, float yaw);
	void move_player(std::size_t player, glm::vec3 position, float yaw);
	// what they stand on takes them along
	void carry_player(std::size_t player, glm::vec3 way);
	void set_weapon(std::size_t player, PlayerWeapon weapon);
	void kill_player(std::size_t player);
	// gets up where it lies
	void revive_player(std::size_t player);
	// goes where it aims, through everything
	void set_flying(std::size_t player, bool is_flying);
	// Changes its body. Returns false if there isn't enough room for the larger one.
	bool set_dragon(std::size_t player, bool is_dragon);
	// an animation of a dragon for so long, without any other effect
	void show_gesture(std::size_t player, const std::string& animation, float seconds);
	// nobody notices it
	void set_hidden(std::size_t player, bool is_hidden);
	// how fast a dragon flies, compared to the usual speed
	void set_dragon_speed(std::size_t player, float part);
	// as Dragon Knights can
	void set_high_jumps(std::size_t player, bool jumps_high);
	// Plays an animation for a skill, such as "skill_cast_self". The character may rush forwards until it strikes. Returns false if it can't begin one now.
	bool begin_cast(std::size_t player, const std::string& animation, float rush_distance = 0.0f);
	// The moments when a skill works, since the last call: the player, and how many there were before in the same animation.
	std::vector<std::pair<std::size_t, std::size_t>> take_casts() { return std::exchange(casts, {}); }
	// rolls to the side, where nobody can hit it
	bool is_rolling(std::size_t player) const;
	bool is_fighting(std::size_t player) const { return get_player(player).fight_end_tick > tick_count; }
	// keeps the weapon in the hands for a while
	void alert_player(std::size_t player);
	// stays until the next one, except that a jump is only for one tick
	void set_input(std::size_t player, const PlayerInput& input);
	void tick();
	uint64_t get_tick_count() const { return tick_count; }

private:
	struct Player;

	Collision& collision;
	struct Memory;
	std::unique_ptr<Memory> memory;
	std::vector<std::unique_ptr<Player>> players;
	std::unique_ptr<Characters> characters;
	uint64_t tick_count = 0;
	std::vector<std::pair<std::size_t, std::size_t>> casts;

	void move(Player& player);
	void fly(Player& player);
	void swim(Player& player, float surface);
	void soar(Player& player);
	void fight(std::size_t index);
	// takes away the part of the velocity that leads into other characters
	glm::vec2 avoid_characters(glm::vec3 position, glm::vec2 velocity) const;
};
} // namespace sim
