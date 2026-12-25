#include "sim/simulation.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>
#include <numbers>
#include <optional>
#include <utility>

#include <Jolt/Jolt.h>

#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Character/CharacterVirtual.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/PhysicsSystem.h>

#include "sim/jolt_types.hpp"

namespace sim
{
namespace
{
constexpr float character_radius = 0.32f;
constexpr float character_height = 1.8f;
constexpr float max_slope_degrees = 50.0f;
// a ball around its body; the wings may touch something
constexpr float dragon_radius = 1.7f;
constexpr float max_step_height = 0.45f;

// in meters and seconds; the speed of running is the original's
constexpr float run_speed = 6.0f;
constexpr float walk_speed = 1.8f;
constexpr float ground_acceleration = 45.0f;
constexpr float air_acceleration = 12.0f;
// More than in reality. With it, both jumps are about as high and take as long as the original's animations, and the levels are built for that.
constexpr float gravity = 20.0f;
constexpr float jump_speed = 9.4f;
constexpr float high_jump_speed = 13.4f;
// of a run that ends in a high jump
constexpr float leap_speed = 8.0f;
constexpr float max_fall_speed = 45.0f;
constexpr float turn_speed = 14.0f;
// whoever falls out of the level comes back
constexpr float rescue_depth = 30.0f;

// a capsule stands along the second axis, with its middle at the origin
JPH::Ref<JPH::Shape> make_human_shape()
{
	const JPH::Quat upright = JPH::Quat::sRotation(JPH::Vec3::sAxisX(), JPH::JPH_PI / 2.0f);
	return JPH::RotatedTranslatedShapeSettings(JPH::Vec3(0.0f, 0.0f, character_height / 2.0f), upright, new JPH::CapsuleShape(character_height / 2.0f - character_radius, character_radius)).Create().Get();
}

JPH::Ref<JPH::Shape> make_dragon_shape()
{
	return JPH::RotatedTranslatedShapeSettings(JPH::Vec3(0.0f, 0.0f, dragon_radius), JPH::Quat::sIdentity(), new JPH::SphereShape(dragon_radius)).Create().Get();
}

glm::vec2 approach(glm::vec2 value, glm::vec2 target, float max_change)
{
	const glm::vec2 change = target - value;
	const float distance = glm::length(change);
	return distance <= max_change ? target : value + change / distance * max_change;
}

float turn_towards(float yaw, float target, float max_change)
{
	const float change = std::remainder(target - yaw, 2.0f * std::numbers::pi_v<float>);
	return std::remainder(yaw + std::clamp(change, -max_change, max_change), 2.0f * std::numbers::pi_v<float>);
}
} // namespace

struct Simulation::Memory
{
	JPH::TempAllocatorImplWithMallocFallback allocator{4 << 20};
};

struct Simulation::Player
{
	PlayerState state;
	PlayerInput input;
	bool is_flying = false;
	bool is_hidden = false;
	bool jumps_high = false;
	float dragon_speed = 1.0f;
	// to the side
	struct Roll
	{
		glm::vec2 direction{0.0f};
		uint64_t start_tick = 0;
	};
	std::optional<Roll> roll;
	// it has jumped, and the water doesn't hold it back
	bool leaves_water = false;
	JPH::Ref<JPH::CharacterVirtual> character;
	PlayerWeapon weapon;
	// the blow that has begun
	std::optional<AnimationFacts> attack;
	std::size_t next_hit = 0;
	bool is_cast = false;
	// of a dragon
	uint64_t gesture_end_tick = 0;
};

Simulation::Simulation(Collision& collision) : collision(collision), memory(std::make_unique<Memory>()) {}

Simulation::~Simulation() = default;

std::size_t Simulation::add_player(glm::vec3 position, float yaw)
{
	JPH::Ref<JPH::CharacterVirtualSettings> settings = new JPH::CharacterVirtualSettings();
	settings->mUp = JPH::Vec3::sAxisZ();
	settings->mMaxSlopeAngle = JPH::DegreesToRadians(max_slope_degrees);
	settings->mShape = make_human_shape();
	// only the lower half can stand on something
	settings->mSupportingVolume = JPH::Plane(JPH::Vec3::sAxisZ(), -character_radius);
	settings->mBackFaceMode = JPH::EBackFaceMode::CollideWithBackFaces;
	settings->mPredictiveContactDistance = 0.1f;
	std::unique_ptr<Player> player = std::make_unique<Player>();
	player->state.position = position;
	player->state.safe_position = position;
	player->state.yaw = yaw;
	player->character = new JPH::CharacterVirtual(settings, to_jolt(position), JPH::Quat::sIdentity(), &collision.get_system());
	players.push_back(std::move(player));
	return players.size() - 1;
}

const PlayerState& Simulation::get_player(std::size_t player) const
{
	return players.at(player)->state;
}

void Simulation::set_state(std::size_t number, const PlayerState& state)
{
	Player& player = *players.at(number);
	player.state = state;
	player.input = {};
	player.attack.reset();
	player.roll.reset();
	player.character->SetPosition(to_jolt(state.position));
	player.character->SetLinearVelocity(to_jolt(state.velocity));
	const JPH::PhysicsSystem& system = collision.get_system();
	player.character->RefreshContacts(system.GetDefaultBroadPhaseLayerFilter(solid_layer), system.GetDefaultLayerFilter(solid_layer), {}, {}, memory->allocator);
}

void Simulation::turn_player(std::size_t player, float yaw)
{
	players.at(player)->state.yaw = yaw;
}

void Simulation::move_player(std::size_t index, glm::vec3 position, float yaw)
{
	Player& player = *players.at(index);
	player.state = {.position = position, .yaw = yaw, .is_dragon = player.state.is_dragon, .safe_position = position};
	player.roll.reset();
	player.leaves_water = false;
	player.character->SetPosition(to_jolt(position));
	player.character->SetLinearVelocity(JPH::Vec3::sZero());
}

void Simulation::set_input(std::size_t player, const PlayerInput& input)
{
	PlayerInput& current = players.at(player)->input;
	current = input;
	// it may come from another machine
	if (!std::isfinite(current.direction.x) || !std::isfinite(current.direction.y)) current.direction = glm::vec2(0.0f);
	const float length = glm::length(current.direction);
	if (length > 1.0f) current.direction /= length;
	const float aim_length = glm::length(current.aim);
	if (!std::isfinite(current.climb)) current.climb = 0.0f;
	current.aim = std::isfinite(aim_length) && aim_length > 0.01f ? current.aim / aim_length : glm::vec3(0.0f);
}

void Simulation::tick()
{
	for (std::size_t i = 0; i < players.size(); i++)
	{
		fight(i);
		Player& player = *players[i];
		// up to the chest, one still walks
		constexpr float swimming_depth = 1.35f;
		constexpr float walking_depth = 1.15f;
		const std::optional<float> surface = player.is_flying || player.state.is_dragon ? std::nullopt : collision.find_water_height(player.state.position);
		player.state.is_swimming = surface && !player.state.is_dead && *surface - player.state.position.z > (player.state.is_swimming ? walking_depth : swimming_depth);
		if (player.is_flying) fly(player);
		else if (player.state.is_dragon) soar(player);
		else if (player.state.is_swimming) swim(player, *surface);
		else move(player);
	}
	tick_count++;
	if (!characters) return;
	std::vector<PlayerBody> bodies;
	for (const std::unique_ptr<Player>& player : players) bodies.push_back({.position = player->state.position, .yaw = player->state.yaw, .can_be_attacked = !player->state.is_dead && !player->is_hidden, .is_dragon = player->state.is_dragon, .evades = player->roll.has_value()});
	characters->tick(tick_count, bodies);
}

void Simulation::set_characters(std::unique_ptr<Characters> new_characters)
{
	characters = std::move(new_characters);
}

glm::vec2 Simulation::avoid_characters(glm::vec3 position, glm::vec2 velocity) const
{
	if (!characters) return velocity;
	for (std::size_t i = 0; i < characters->get_count(); i++)
	{
		const CharacterState& other = characters->get_state(i);
		const world::Character& source = characters->get_source(i);
		// the shapes of buildings are solid anyway
		if (!other.is_awake || other.is_dead || source.building) continue;
		const float height = position.z - other.position.z;
		if (height > source.height || height < -character_height) continue;
		const glm::vec2 way = glm::vec2(other.position - position);
		const float distance = glm::length(way);
		if (distance >= character_radius + source.radius || distance < 0.01f) continue;
		const glm::vec2 direction = way / distance;
		velocity -= direction * std::max(glm::dot(velocity, direction), 0.0f);
	}
	return velocity;
}

void Simulation::set_weapon(std::size_t player, PlayerWeapon weapon)
{
	players.at(player)->weapon = std::move(weapon);
}

void Simulation::alert_player(std::size_t player)
{
	constexpr uint64_t ticks = 6 * ticks_per_second;
	players.at(player)->state.fight_end_tick = tick_count + ticks;
}

void Simulation::carry_player(std::size_t index, glm::vec3 way)
{
	Player& player = *players.at(index);
	player.state.position += way;
	player.state.safe_position += way;
	player.character->SetPosition(to_jolt(player.state.position));
}

void Simulation::kill_player(std::size_t index)
{
	Player& player = *players.at(index);
	if (player.state.is_dead) return;
	player.attack.reset();
	player.state.is_dead = true;
	player.state.animation = player.state.is_dragon ? "Die_Dragon_01" : "die_melee_01";
	player.state.animation_tick = tick_count;
}

void Simulation::revive_player(std::size_t index)
{
	PlayerState& state = players.at(index)->state;
	state.is_dead = false;
	state.animation.clear();
}

void Simulation::set_flying(std::size_t player, bool is_flying)
{
	players.at(player)->is_flying = is_flying;
}

bool Simulation::set_dragon(std::size_t index, bool is_dragon)
{
	// off the ground at once
	constexpr float rise = 2.5f;
	Player& player = *players.at(index);
	PlayerState& state = player.state;
	if (state.is_dragon == is_dragon) return true;
	if (is_dragon)
	{
		const glm::vec3 middle = state.position + glm::vec3(0.0f, 0.0f, dragon_radius + 0.1f);
		if (collision.cast_sphere(middle, dragon_radius * 0.9f, {0.0f, 0.0f, 1.0f}, rise).has_value()) return false;
		state.position.z += rise;
	}
	state.is_dragon = is_dragon;
	state.is_swimming = false;
	player.attack.reset();
	state.animation.clear();
	const JPH::Ref<JPH::Shape> shape = is_dragon ? make_dragon_shape() : make_human_shape();
	// whatever it touches pushes it out later
	const JPH::PhysicsSystem& system = collision.get_system();
	player.character->SetShape(shape, std::numeric_limits<float>::max(), system.GetDefaultBroadPhaseLayerFilter(solid_layer), system.GetDefaultLayerFilter(solid_layer), {}, {}, memory->allocator);
	player.character->SetPosition(to_jolt(state.position));
	return true;
}

void Simulation::show_gesture(std::size_t index, const std::string& animation, float seconds)
{
	Player& player = *players.at(index);
	if (!player.state.is_dragon || player.state.is_dead) return;
	player.state.animation = animation;
	player.state.animation_tick = tick_count;
	player.gesture_end_tick = tick_count + uint64_t(seconds * float(ticks_per_second));
}

void Simulation::soar(Player& player)
{
	constexpr float speed = 20.0f;
	constexpr float slow_speed = 8.0f;
	constexpr float side_part = 0.7f;
	constexpr float climb_speed = 10.0f;
	constexpr float acceleration = 22.0f;
	constexpr float yaw_speed = 3.5f;
	constexpr float water_distance = 0.5f;
	PlayerState& state = player.state;
	JPH::CharacterVirtual& character = *player.character;
	const PlayerInput& input = player.input;
	const glm::vec2 view = glm::length(glm::vec2(input.aim)) > 0.01f ? glm::normalize(glm::vec2(input.aim)) : glm::vec2(std::sin(state.yaw), std::cos(state.yaw));
	const glm::vec3 aim = input.aim == glm::vec3(0.0f) ? glm::vec3(view, 0.0f) : input.aim;
	const float forwards = glm::dot(input.direction, view);
	// backwards, it doesn't dive
	const glm::vec3 ahead = forwards > 0.0f ? aim * forwards : glm::vec3(view, 0.0f) * forwards * side_part;
	glm::vec3 target = (ahead + glm::vec3(input.direction - view * forwards, 0.0f) * side_part) * (input.walks ? slow_speed : speed) * player.dragon_speed;
	target.z += std::clamp(input.climb, -1.0f, 1.0f) * climb_speed;
	if (state.is_dead) target = glm::vec3(0.0f, 0.0f, -max_fall_speed * 0.4f);
	const glm::vec3 change = target - state.velocity;
	const float needed = glm::length(change);
	const float possible = acceleration * seconds_per_tick;
	const glm::vec3 velocity = needed <= possible ? target : state.velocity + change / needed * possible;
	character.SetLinearVelocity(to_jolt(velocity));
	const JPH::PhysicsSystem& system = collision.get_system();
	character.Update(seconds_per_tick, JPH::Vec3::sZero(), system.GetDefaultBroadPhaseLayerFilter(dragon_layer), system.GetDefaultLayerFilter(dragon_layer), {}, {}, memory->allocator);
	const glm::vec3 last_position = state.position;
	state.position = to_glm(character.GetPosition());
	if (const std::optional<float> surface = collision.find_water_height(state.position); surface && state.position.z < *surface + water_distance)
	{
		state.position.z = *surface + water_distance;
		character.SetPosition(to_jolt(state.position));
	}
	const glm::vec3 actual = (state.position - last_position) / seconds_per_tick;
	state.velocity = glm::length(actual) < glm::length(velocity) ? actual : velocity;
	state.is_on_ground = false;
	state.air_seconds = 0.0f;
	if (state.is_dead) return;
	if (tick_count >= player.gesture_end_tick) state.animation.clear();
	if (glm::length(input.direction) > 0.1f || input.attacks) state.yaw = turn_towards(state.yaw, std::atan2(view.x, view.y), yaw_speed * seconds_per_tick);
	if (state.position.z < collision.get_lowest_height() - rescue_depth)
	{
		state.position = state.safe_position;
		character.SetPosition(to_jolt(state.position));
	}
}

void Simulation::set_hidden(std::size_t player, bool is_hidden)
{
	players.at(player)->is_hidden = is_hidden;
}

bool Simulation::is_rolling(std::size_t player) const
{
	return players.at(player)->roll.has_value();
}

void Simulation::set_dragon_speed(std::size_t player, float part)
{
	players.at(player)->dragon_speed = part;
}

void Simulation::set_high_jumps(std::size_t player, bool jumps_high)
{
	players.at(player)->jumps_high = jumps_high;
}

void Simulation::swim(Player& player, float surface)
{
	constexpr float speed = 3.6f;
	constexpr float slow_speed = 1.8f;
	constexpr float acceleration = 8.0f;
	// how deep the feet are while the head is above the water
	constexpr float floating_depth = 1.4f;
	constexpr float rising_speed = 2.0f;
	constexpr float brake = 14.0f;
	// of the speed in a second
	constexpr float drag = 6.0f;
	PlayerState& state = player.state;
	JPH::CharacterVirtual& character = *player.character;
	player.attack.reset();
	player.roll.reset();
	glm::vec2 horizontal = approach(glm::vec2(state.velocity), player.input.direction * (player.input.walks ? slow_speed : speed), acceleration * seconds_per_tick);
	// whoever falls into it goes down a bit first
	const float wanted = std::clamp((surface - floating_depth - state.position.z) * 4.0f, -1.0f, rising_speed);
	const float slowed = state.velocity.z * (1.0f - drag * seconds_per_tick);
	float vertical = slowed < wanted ? std::min(slowed + brake * seconds_per_tick, wanted) : std::max(slowed - brake * seconds_per_tick, wanted);
	// out of the water, onto a bank or just for fun
	if (player.leaves_water)
	{
		horizontal = glm::vec2(state.velocity);
		vertical = state.velocity.z - gravity * seconds_per_tick;
		player.leaves_water = vertical > 0.0f;
	}
	else if (player.input.jumps && surface - state.position.z < floating_depth + 0.2f)
	{
		constexpr float high_speed = 11.5f;
		vertical = player.jumps_high ? high_speed : jump_speed;
		if (glm::length(player.input.direction) > 0.1f) horizontal = player.input.direction * run_speed;
		player.leaves_water = true;
	}
	player.input.jumps = false;
	character.SetLinearVelocity(to_jolt(glm::vec3(horizontal, vertical)));
	JPH::CharacterVirtual::ExtendedUpdateSettings settings;
	settings.mWalkStairsStepUp = JPH::Vec3(0.0f, 0.0f, max_step_height);
	settings.mStickToFloorStepDown = JPH::Vec3::sZero();
	const JPH::PhysicsSystem& system = collision.get_system();
	character.ExtendedUpdate(seconds_per_tick, JPH::Vec3(0.0f, 0.0f, -gravity), settings, system.GetDefaultBroadPhaseLayerFilter(solid_layer), system.GetDefaultLayerFilter(solid_layer), {}, {}, memory->allocator);
	const glm::vec3 last_position = state.position;
	state.position = to_glm(character.GetPosition());
	const glm::vec3 actual = (state.position - last_position) / seconds_per_tick;
	// what was in the way takes the speed
	state.velocity = glm::vec3(glm::length(glm::vec2(actual)) < glm::length(horizontal) ? glm::vec2(actual) : horizontal, vertical);
	state.is_on_ground = false;
	state.air_seconds = 0.0f;
	if (glm::length(player.input.direction) > 0.1f) state.yaw = turn_towards(state.yaw, std::atan2(player.input.direction.x, player.input.direction.y), turn_speed * 0.5f * seconds_per_tick);
}

void Simulation::fly(Player& player)
{
	constexpr float speed = 25.0f;
	constexpr float slow_speed = 6.0f;
	PlayerState& state = player.state;
	const glm::vec2 direction = player.input.direction;
	const glm::vec2 view = glm::length(glm::vec2(player.input.aim)) > 0.01f ? glm::normalize(glm::vec2(player.input.aim)) : glm::vec2(std::sin(state.yaw), std::cos(state.yaw));
	const glm::vec3 aim = player.input.aim == glm::vec3(0.0f) ? glm::vec3(view, 0.0f) : player.input.aim;
	const float forwards = glm::dot(direction, view);
	state.position += (aim * forwards + glm::vec3(direction - view * forwards, 0.0f)) * (player.input.walks ? slow_speed : speed) * seconds_per_tick;
	state.safe_position = state.position;
	state.velocity = glm::vec3(0.0f);
	state.air_seconds = 0.0f;
	state.is_on_ground = true;
	if (glm::length(direction) > 0.1f) state.yaw = std::atan2(view.x, view.y);
	player.attack.reset();
	player.character->SetPosition(to_jolt(state.position));
	player.character->SetLinearVelocity(JPH::Vec3::sZero());
}

bool Simulation::begin_cast(std::size_t index, const std::string& animation, float rush_distance)
{
	constexpr float usual_seconds = 0.8f;
	Player& player = *players.at(index);
	if (player.attack || player.roll || player.state.is_dead || !player.state.is_on_ground || !characters) return false;
	const std::string name = animation + "_" + player.weapon.name;
	AnimationFacts facts{.seconds = usual_seconds};
	if (player.weapon.animation_times)
	{
		if (const auto found = player.weapon.animation_times->find(name); found != player.weapon.animation_times->end()) facts = found->second;
	}
	if (!facts.casts.empty()) facts.blows = facts.casts;
	if (facts.blows.empty()) facts.blows = {facts.seconds * 0.5f};
	if (rush_distance > 0.0f) facts.speeds = {{0.0f, rush_distance / std::max(facts.blows.front(), 0.1f)}, {facts.blows.front(), 0.0f}};
	player.attack = std::move(facts);
	player.is_cast = true;
	player.next_hit = 0;
	player.state.animation = name;
	player.state.animation_tick = tick_count;
	const glm::vec3 aim = player.input.aim;
	if (glm::length(glm::vec2(aim)) > 0.01f) player.state.yaw = std::atan2(aim.x, aim.y);
	alert_player(index);
	return true;
}

void Simulation::fight(std::size_t index)
{
	constexpr uint32_t blow_count = 5;
	constexpr float usual_seconds = 0.7f;
	// how far and how much to the side somebody may be to turn there: with a weapon in the hand, and with a bow
	constexpr float turn_distance = 3.5f;
	constexpr float turn_angle = 1.9f;
	Player& player = *players[index];
	PlayerState& state = player.state;
	if (state.is_dead || state.is_swimming || state.is_dragon || !characters) return;
	const CharacterId id = CharacterId(index);
	const glm::vec3 view(std::sin(state.yaw), std::cos(state.yaw), 0.0f);
	const glm::vec3 aim = player.input.aim == glm::vec3(0.0f) ? view : player.input.aim;
	if (player.attack)
	{
		const AnimationFacts& attack = *player.attack;
		const float seconds = float(tick_count - state.animation_tick) * seconds_per_tick;
		while (player.next_hit < attack.blows.size() && seconds >= attack.blows[player.next_hit])
		{
			player.next_hit++;
			if (player.is_cast)
			{
				casts.emplace_back(index, player.next_hit - 1);
				continue;
			}
			// all of them together are worth one
			const float strength = 1.0f / float(attack.blows.size());
			if (!player.weapon.shoots)
			{
				characters->strike(id, player.weapon.reach, strength);
				continue;
			}
			characters->shoot_at(id, characters->find_focus(id, aim), aim, {.kind = rpg::DamageKind::Ranged, .strength = strength, .flight_look = "Arrow_Fly", .end_look = "Arrow_Impact"});
		}
		if (seconds < attack.seconds) return;
		player.attack.reset();
		state.animation.clear();
		state.next_blow = player.input.attacks ? (state.next_blow + 1) % blow_count : 0;
	}
	if (!player.input.attacks || !state.is_on_ground || player.roll) return;
	const std::string name = player.weapon.shoots ? "ranged_0_" + player.weapon.name : std::format("melee_01_0{}_{}", state.next_blow + 1, player.weapon.name);
	AnimationFacts facts{.seconds = usual_seconds};
	if (player.weapon.animation_times)
	{
		if (const auto found = player.weapon.animation_times->find(name); found != player.weapon.animation_times->end()) facts = found->second;
	}
	if (facts.blows.empty()) facts.blows = {facts.seconds * 0.5f};
	player.attack = std::move(facts);
	player.is_cast = false;
	player.next_hit = 0;
	state.animation = name;
	state.animation_tick = tick_count;
	alert_player(index);
	const std::optional<glm::vec3> target = player.weapon.shoots ? std::optional(aim) : characters->find_aim(id, aim, turn_angle, turn_distance);
	if (target && glm::length(glm::vec2(*target)) > 0.01f) state.yaw = std::atan2(target->x, target->y);
}

void Simulation::move(Player& player)
{
	PlayerState& state = player.state;
	JPH::CharacterVirtual& character = *player.character;
	if (state.is_dead) player.input = {};
	glm::vec2 target = player.input.direction * (player.input.walks ? walk_speed : run_speed);
	if (player.attack)
	{
		// the blow itself moves the character
		const float speed = player.attack->get_speed(float(tick_count - state.animation_tick) * seconds_per_tick);
		target = glm::vec2(std::sin(state.yaw), std::cos(state.yaw)) * speed;
		player.input.jumps = false;
	}
	const bool is_supported = character.GetGroundState() == JPH::CharacterVirtual::EGroundState::OnGround;
	const bool can_jump = is_supported && state.velocity.z <= 0.1f;
	// it doesn't get slower before it lands
	if (!is_supported) target *= std::max(glm::length(glm::vec2(state.velocity)) / run_speed, 1.0f);
	player.leaves_water = false;
	// How fast it is after how many seconds; that is how the animations move.
	constexpr float roll_seconds = 0.6f;
	constexpr float first_roll_speed = 12.0f;
	constexpr float last_roll_speed = 5.0f;
	if (player.roll && (float(tick_count - player.roll->start_tick) * seconds_per_tick >= roll_seconds || state.is_dead || state.air_seconds > 0.3f))
	{
		player.roll.reset();
		if (!state.is_dead) state.animation.clear();
	}
	if (const glm::vec2 aim(player.input.aim); can_jump && player.input.jumps && !player.roll && !player.input.walks && glm::length(aim) > 0.01f)
	{
		// only if it goes sideways, as seen by whoever plays
		constexpr float min_side_part = 0.85f;
		const glm::vec2 view = glm::normalize(aim);
		const float side = glm::dot(player.input.direction, glm::vec2(view.y, -view.x));
		if (std::abs(side) > min_side_part)
		{
			player.roll = Player::Roll{.direction = glm::normalize(player.input.direction), .start_tick = tick_count};
			state.yaw = std::atan2(view.x, view.y);
			state.animation = side > 0.0f ? "jump_r" : "jump_l";
			state.animation_tick = tick_count;
		}
	}
	if (player.roll) player.input.jumps = false;
	const bool leaps = can_jump && player.input.jumps && player.jumps_high && !player.input.walks && glm::length(player.input.direction) > 0.1f;
	const float roll_part = player.roll ? float(tick_count - player.roll->start_tick) * seconds_per_tick / roll_seconds : 0.0f;
	const glm::vec2 horizontal = player.roll ? player.roll->direction * glm::mix(first_roll_speed, last_roll_speed, roll_part) : leaps ? glm::normalize(player.input.direction) * leap_speed : avoid_characters(state.position, approach(glm::vec2(state.velocity), target, (is_supported ? ground_acceleration : air_acceleration) * seconds_per_tick));
	float vertical = std::max(state.velocity.z - gravity * seconds_per_tick, -max_fall_speed);
	if (can_jump) vertical = !player.input.jumps ? 0.0f : player.jumps_high ? high_jump_speed : jump_speed;
	player.input.jumps = false;
	glm::vec3 velocity(horizontal, vertical);
	const bool jumps = vertical > 0.1f;

	// slopes don't slow anybody down: they can be walked on or not at all
	const float min_ground_z = std::cos(glm::radians(max_slope_degrees));
	glm::vec3 wanted = velocity;
	if (const glm::vec3 ground = to_glm(character.GetGroundNormal()); is_supported && !jumps && ground.z >= min_ground_z) wanted.z = -glm::dot(glm::vec2(ground), horizontal) / ground.z;
	character.SetLinearVelocity(to_jolt(wanted));
	JPH::CharacterVirtual::ExtendedUpdateSettings settings;
	settings.mWalkStairsStepUp = JPH::Vec3(0.0f, 0.0f, max_step_height);
	// down slopes and stairs, one doesn't jump from step to step
	settings.mStickToFloorStepDown = jumps ? JPH::Vec3::sZero() : JPH::Vec3(0.0f, 0.0f, -max_step_height);
	const JPH::PhysicsSystem& system = collision.get_system();
	character.ExtendedUpdate(seconds_per_tick, JPH::Vec3(0.0f, 0.0f, -gravity), settings, system.GetDefaultBroadPhaseLayerFilter(solid_layer), system.GetDefaultLayerFilter(solid_layer), {}, {}, memory->allocator);
	// nor does one take off at the upper end
	if (is_supported && !jumps && character.GetGroundState() == JPH::CharacterVirtual::EGroundState::InAir) character.StickToFloor(settings.mStickToFloorStepDown, system.GetDefaultBroadPhaseLayerFilter(solid_layer), system.GetDefaultLayerFilter(solid_layer), {}, {}, memory->allocator);

	const glm::vec3 last_position = state.position;
	state.position = to_glm(character.GetPosition());
	state.is_on_ground = character.GetGroundState() == JPH::CharacterVirtual::EGroundState::OnGround;
	state.air_seconds = state.is_on_ground ? 0.0f : state.air_seconds + seconds_per_tick;
	// what was in the way takes the speed; without that, one would run on the spot and shoot off at the end of a wall
	const glm::vec3 actual = (state.position - last_position) / seconds_per_tick;
	const float speed = glm::length(horizontal);
	const bool is_blocked = !state.is_on_ground || std::ranges::any_of(character.GetActiveContacts(), [&](const auto& contact)
	{
		const glm::vec3 normal = to_glm(contact.mSurfaceNormal);
		return contact.mHadCollision && normal.z < min_ground_z && glm::dot(glm::vec2(normal), horizontal) < 0.0f;
	});
	if (speed > 0.0f && is_blocked)
	{
		const float progress = std::clamp(glm::dot(glm::vec2(actual), horizontal) / (speed * speed), 0.0f, 1.0f);
		velocity = glm::vec3(horizontal * progress, velocity.z);
	}
	// the ceiling
	if (velocity.z > 0.0f && actual.z < velocity.z * 0.5f) velocity.z = 0.0f;
	if (state.is_on_ground && !jumps) velocity.z = 0.0f;
	state.velocity = velocity;
	if (glm::length(player.input.direction) > 0.1f && !player.attack && !player.roll) state.yaw = turn_towards(state.yaw, std::atan2(player.input.direction.x, player.input.direction.y), turn_speed * seconds_per_tick);

	// at an edge, it could slip off again
	const auto has_firm_ground = [&] { return collision.cast_ray(state.position + glm::vec3(0.0f, 0.0f, max_step_height), glm::vec3(0.0f, 0.0f, -1.0f), max_step_height * 1.2f).has_value(); };
	if (state.is_on_ground && has_firm_ground()) state.safe_position = state.position;
	else if (state.position.z < collision.get_lowest_height() - rescue_depth)
	{
		state.position = state.safe_position;
		state.velocity = glm::vec3(0.0f);
		character.SetPosition(to_jolt(state.position));
	}
}
} // namespace sim
