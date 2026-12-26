#include "sim/characters.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <utility>

#include "formats/text.hpp"
#include "sim/script_values.hpp"
#include "sim/time.hpp"

namespace sim
{
namespace
{
constexpr float turn_speed = 6.0f;
// the scripts of characters that are a bit further away than they can be seen go on, so that nobody sees them begin
constexpr float awake_margin = 15.0f;
constexpr double rest_seconds = 1.0;
constexpr double very_far = 1.0e6;
constexpr double max_action_seconds = 3600.0;

std::string get_variable_key(CharacterId owner, const std::string& name)
{
	return std::format("{}/{}", owner, name);
}
} // namespace

Characters::Characters(const Collision& collision, Navigation& navigation, Setup setup) : collision(collision), navigation(navigation), level_directory(formats::to_lower(setup.level_directory)), points(std::move(setup.points)), paths(std::move(setup.paths)), get_animation_times(std::move(setup.get_animation_times)), random(setup.seed), factions(std::move(setup.factions)), faction_names{"player"}, scripts(std::move(setup.read_script))
{
	std::erase_if(points, [&](const auto& entry) { return formats::to_lower(entry.second.level_directory) != level_directory; });
	for (world::Character& character : setup.characters) add(std::move(character));
	add_functions();
	add_variable_functions();
	add_movement_functions();
	add_question_functions();
	add_fight_functions();
}

// the runs have to end before the scripts
Characters::~Characters()
{
	characters.clear();
}

std::size_t Characters::add(world::Character source)
{
	Character character{.source = std::move(source)};
	if (get_animation_times) character.animation_times = get_animation_times(character.source.model_file);
	character.state.position = character.source.position;
	character.state.yaw = get_yaw(character.source.direction);
	character.running_speed = character.source.running_speed;
	character.own_combat = character.source.combat;
	character.fighter = rpg::make_fighter(character.source.combat);
	if (character.source.building) character.fighter.max_health = character.source.building->health;
	character.state.health = character.state.max_health = character.fighter.max_health;
	character.faction = get_faction_index(character.source.faction);
	character.is_summoned = formats::to_lower(character.source.faction) == "playersummoned";
	// people have animations for all weapons, so the one that they hold tells which ones to take
	if (character.source.weapon.empty() && character.animation_times && character.animation_times->contains("still_ua")) character.source.weapon = "ua";
	put_on_ground(character, 1.0f, 2.0f);
	ids.insert_or_assign(formats::to_lower(character.source.name), to_id(characters.size()));
	characters.push_back(std::move(character));
	return characters.size() - 1;
}

std::optional<std::size_t> Characters::find_index(const std::string& name) const
{
	const auto id = ids.find(formats::to_lower(name));
	return id == ids.end() ? std::nullopt : std::optional(std::size_t(id->second - first_character_id));
}

void Characters::set_on_stage(std::size_t character, bool is_on_stage)
{
	characters.at(character).state.is_on_stage = is_on_stage;
}

void Characters::set_min_level(std::size_t index, int level)
{
	Character& character = characters.at(index);
	const world::CombatValues& own = character.own_combat;
	// Buildings have no levels. Small animals don't become monsters.
	if (character.source.building || (own.level <= 1 && own.experience <= 0)) return;
	if (own.level < 1 || std::max(own.level, level) == character.source.combat.level) return;
	character.source.combat = rpg::raise_level(own, level);
	const float part = character.state.health / character.state.max_health;
	character.fighter = rpg::make_fighter(character.source.combat);
	character.state.max_health = character.fighter.max_health;
	character.state.health = character.state.max_health * part;
}

void Characters::set_script(std::size_t index, const std::string& script)
{
	Character& character = characters.at(index);
	character.source.script = script;
	character.run.reset();
	character.action.reset();
	character.state.animation.clear();
	character.mood = Mood::Calm;
	character.state.is_fighting = character.is_peaceful = character.needs_new_run = false;
	character.is_initialized = character.has_failed = character.is_handling_event = character.has_handled_event = character.is_usual_run = false;
	character.rest_tick = 0;
	character.wanted_events.clear();
	character.pending_events.clear();
	character.path.reset();
}

void Characters::teleport(std::size_t index, glm::vec3 position, std::optional<float> yaw)
{
	Character& character = characters.at(index);
	character.state.position = position;
	if (yaw) character.state.yaw = *yaw;
	character.order.reset();
	// where it was going to isn't the way anymore; the script finds out by itself
	if (character.action && !std::holds_alternative<Wait>(character.action->task)) character.action->end_tick = 0;
	put_on_ground(character, 1.0f, 2.0f);
}

void Characters::shift(std::size_t index, glm::vec3 way)
{
	characters.at(index).state.position += way;
}

bool Characters::can_see(std::size_t index, CharacterId target) const
{
	constexpr glm::vec3 eyes(0.0f, 0.0f, 1.5f);
	const Character& character = characters.at(index);
	const std::optional<glm::vec3> position = find_position(target);
	if (!position || character.state.is_dead || !character.state.is_on_stage) return false;
	const glm::vec3 way = *position - character.state.position;
	const float distance = glm::length(way);
	return distance < character.source.sight && (distance < 0.1f || !collision.cast_ray(character.state.position + eyes, way / distance, distance));
}

CharacterMemory Characters::remember(std::size_t index) const
{
	const CharacterState& state = characters.at(index).state;
	CharacterMemory memory{.position = state.position, .yaw = state.yaw, .health = state.health / state.max_health, .is_dead = state.is_dead};
	const auto variable = variable_indices.find(get_variable_key(to_id(index), "StartPos"));
	if (variable == variable_indices.end() || !variables[variable->second].is_used) return memory;
	glm::vec3 position(0.0f);
	const std::vector<ScriptValue>& values = variables[variable->second].values;
	for (std::size_t i = 0; i < 3; i++)
	{
		const double* const value = i < values.size() ? std::get_if<double>(&values[i]) : nullptr;
		if (!value) return memory;
		position[int(i)] = float(*value);
	}
	memory.start_position = position;
	return memory;
}

void Characters::restore(std::size_t index, const CharacterMemory& memory)
{
	Character& character = characters.at(index);
	character.state.position = memory.position;
	character.state.yaw = memory.yaw;
	if (memory.start_position)
	{
		const CharacterId owner = to_id(index);
		Variable variable{.owner = owner, .name = "StartPos", .values = give(*memory.start_position).values};
		const auto [entry, is_new] = variable_indices.try_emplace(get_variable_key(owner, variable.name), variables.size());
		if (is_new) variables.push_back(std::move(variable));
		else variables[entry->second] = std::move(variable);
	}
	set_health(index, memory.health);
	if (!memory.is_dead) return;
	kill(index, no_character);
	std::erase_if(reports, [&](const Report& report) { return report.kind == Report::Kind::Death && report.character == index; });
}

void Characters::set_speeds(std::size_t index, std::optional<float> walking_speed, std::optional<float> running_speed)
{
	Character& character = characters.at(index);
	if (walking_speed) character.source.walking_speed = std::max(*walking_speed, 0.1f);
	if (running_speed) character.running_speed = character.source.running_speed = std::max(*running_speed, 0.1f);
}

void Characters::hold(std::size_t index, bool is_held)
{
	Character& character = characters.at(index);
	if (character.is_held == is_held) return;
	character.is_held = is_held;
	character.held_yaw.reset();
	character.state.animation.clear();
	if (!is_held || !character.order) return;
	// it still turns to where it was told
	const Turn* const turn = std::get_if<Turn>(&character.order->action.task);
	if (!turn) return;
	character.held_yaw = turn->yaw;
	character.order.reset();
}

bool Characters::has_order(std::size_t index) const
{
	const Character& character = characters.at(index);
	return character.order && !std::holds_alternative<Turn>(character.order->action.task);
}

void Characters::look_at(std::size_t index, glm::vec3 position)
{
	Character& character = characters.at(index);
	const glm::vec3 way = position - character.state.position;
	if (glm::length(glm::vec2(way)) > 0.01f) character.held_yaw = get_yaw(way);
}

float Characters::get_wanted_yaw(std::size_t character) const
{
	return characters.at(character).held_yaw.value_or(characters.at(character).state.yaw);
}

void Characters::show_animation(std::size_t index, const std::string& animation)
{
	CharacterState& state = characters.at(index).state;
	state.animation = animation;
	state.animation_tick = tick_count;
}

float Characters::get_animation_time(const Character& character, const std::string& animation) const
{
	if (!character.animation_times) return 0.0f;
	const auto time = character.animation_times->find(animation);
	return time == character.animation_times->end() ? 0.0f : time->second.seconds;
}

void Characters::order_walk(std::size_t character, glm::vec3 destination, bool runs, const std::string& text)
{
	constexpr double max_seconds = 120.0;
	characters.at(character).order = Order{.action = make_walk({destination}, close_enough, max_seconds, runs), .text = text};
}

void Characters::order_animation(std::size_t index, const std::string& animation, const std::string& text)
{
	Character& character = characters.at(index);
	character.state.animation = formats::to_lower(animation);
	character.state.animation_tick = tick_count;
	character.order = Order{.action = {.task = Animate(), .end_tick = std::max(get_tick_in(double(get_animation_time(character, character.state.animation))), tick_count + 1)}, .text = text};
}

void Characters::order_approach(std::size_t index, CharacterId target, const std::string& text)
{
	constexpr double max_seconds = 120.0;
	constexpr float gap = 1.0f;
	constexpr float usual_radius = 0.4f;
	constexpr float run_distance = 8.0f;
	Character& character = characters.at(index);
	const Character* const other = find(target);
	const float distance = character.source.radius + (other ? other->source.radius : usual_radius) + gap;
	character.order = Order{.action = {.task = Follow{.target = target, .min_distance = distance, .max_distance = distance + run_distance, .abandon_distance = std::numeric_limits<float>::max(), .ends = true}, .end_tick = get_tick_in(max_seconds)}, .text = text};
}

void Characters::order_follow(std::size_t character, CharacterId target, float min_distance, float max_distance, float abandon_distance)
{
	characters.at(character).order = Order{.action = {.task = Follow{.target = target, .min_distance = min_distance, .max_distance = max_distance, .abandon_distance = abandon_distance}, .end_tick = std::numeric_limits<uint64_t>::max()}, .text = {}};
}

void Characters::order_turn(std::size_t character, float yaw)
{
	constexpr double max_seconds = 3.0;
	characters.at(character).order = Order{.action = {.task = Turn{.yaw = yaw}, .end_tick = get_tick_in(max_seconds)}, .text = {}};
}

void Characters::set_fixed(std::size_t character, bool is_fixed)
{
	characters.at(character).source.is_fixed = is_fixed;
}

void Characters::cancel_orders(std::size_t character)
{
	characters.at(character).order.reset();
}

std::vector<Characters::Report> Characters::take_reports()
{
	return std::exchange(reports, {});
}

const world::Character& Characters::get_source(std::size_t character) const
{
	return characters.at(character).source;
}

const CharacterState& Characters::get_state(std::size_t character) const
{
	return characters.at(character).state;
}

void Characters::raise_event(const std::string& name, bool value)
{
	const std::string function = std::format("Event{}_{}", name, value ? "True" : "False");
	for (Character& character : characters)
	{
		if (std::ranges::contains(character.wanted_events, function)) character.pending_events.push_back(function);
	}
}

void Characters::tick(uint64_t new_tick_count, std::span<const PlayerBody> new_players)
{
	tick_count = new_tick_count;
	players.assign(new_players.begin(), new_players.end());
	if (player_fighters.size() < players.size()) player_fighters.resize(players.size());
	remember_attitudes();
	tick_projectiles();
	tick_zones();
	for (std::size_t i = 0; i < characters.size(); i++)
	{
		Character& character = characters[i];
		character.state.speed = 0.0f;
		if (character.state.is_dead) fall(character);
		// whoever has an order does it, even if nobody sees it
		character.state.is_awake = character.state.is_on_stage && !character.state.is_dead && (character.order || character.is_held || should_be_awake(character));
		if (!character.state.is_awake) continue;
		current = to_id(i);
		if (character.source.building)
		{
			tick_building(character);
			continue;
		}
		if (character.order)
		{
			if (tick_count < character.order->action.end_tick && !act(character, character.order->action)) continue;
			reports.push_back({.kind = Report::Kind::OrderDone, .character = i, .text = character.order->text});
			character.order.reset();
			character.state.animation.clear();
			continue;
		}
		if (character.is_held)
		{
			if (character.held_yaw) act(character, Turn{.yaw = *character.held_yaw});
			continue;
		}
		tick_conditions(character);
		if (character.state.is_dead || suffer(character)) continue;
		if (tick_count < character.stagger_end_tick)
		{
			reel(character);
			continue;
		}
		// not all at the same time
		constexpr uint64_t think_interval = 15;
		if ((tick_count + i) % think_interval == 0) think(character);
		if (character.mood == Mood::Fighting) keep_apart(character);
		if (std::exchange(character.needs_new_run, false))
		{
			character.run.reset();
			character.action.reset();
			character.state.animation.clear();
			character.is_handling_event = character.has_handled_event = character.is_usual_run = false;
			character.rest_tick = 0;
		}
		if (character.action && !character.pending_events.empty() && !character.is_handling_event) character.action.reset();
		if (character.action)
		{
			if (tick_count < character.action->end_tick && !act(character, *character.action)) continue;
			character.action.reset();
			character.state.animation.clear();
		}
		run_script(character);
	}
	current = no_character;
}

bool Characters::should_be_awake(const Character& character) const
{
	if (character.is_always_awake) return true;
	const float distance = character.source.max_distance + awake_margin;
	return std::ranges::any_of(players, [&](const PlayerBody& player) { return glm::distance(player.position, character.state.position) < distance; });
}

void Characters::run_script(Character& character)
{
	if (character.has_failed || (tick_count < character.rest_tick && character.pending_events.empty())) return;
	const std::vector<ScriptValue> owner{double(current)};
	if (std::exchange(character.has_handled_event, false))
	{
		character.run.reset();
		character.is_handling_event = false;
	}
	if (!character.pending_events.empty() && !character.is_handling_event)
	{
		character.run = scripts.start(character.source.script, character.pending_events.front(), owner);
		character.pending_events.erase(character.pending_events.begin());
		character.is_handling_event = character.run != nullptr;
		character.is_usual_run = false;
		character.state.animation.clear();
	}
	if (!character.run)
	{
		character.is_usual_run = character.is_initialized;
		const bool is_calm = character.mood == Mood::Calm || !character.is_initialized;
		const char* const behavior = !character.is_initialized ? "Initialize" : is_calm ? "BehaveNormal" : character.mood == Mood::Returning ? "BehaveRepel" : character.is_primary ? "BehaveCombatPrimary" : "BehaveCombatSecondary";
		character.run = scripts.start(character.source.script, behavior, owner);
		if (!character.run && !is_calm)
		{
			// it doesn't know what to do then, so it goes on as before
			character.is_peaceful = character.is_peaceful || character.mood == Mood::Fighting;
			character.mood = Mood::Calm;
			character.state.is_fighting = false;
			return;
		}
		if (!character.run && character.is_initialized) character.has_failed = true;
		character.is_initialized = true;
		if (!character.run) return;
	}
	const ScriptHost::Status status = scripts.resume(*character.run, {});
	if (status == ScriptHost::Status::Waiting) return;
	character.run.reset();
	character.action.reset();
	character.state.animation.clear();
	character.is_handling_event = false;
	// some only fail in fights, as they call themselves without an end
	if (status == ScriptHost::Status::Failed && character.mood != Mood::Calm)
	{
		character.is_peaceful = true;
		character.mood = Mood::Calm;
		character.state.is_fighting = false;
	}
	else character.has_failed = status == ScriptHost::Status::Failed;
	// the usual function never ends by itself; if it does, it begins again, but not all the time
	character.rest_tick = character.is_usual_run ? get_tick_in(rest_seconds) : tick_count;
	character.is_usual_run = false;
}

bool Characters::act(Character& character, Action& action)
{
	if (Walk* const walk = std::get_if<Walk>(&action.task)) return act(character, *walk);
	if (const Turn* const turn = std::get_if<Turn>(&action.task)) return act(character, *turn);
	if (Follow* const follow = std::get_if<Follow>(&action.task)) return act(character, *follow);
	if (SeekSight* const seek = std::get_if<SeekSight>(&action.task)) return act(character, *seek);
	if (Attack* const attack = std::get_if<Attack>(&action.task)) return act(character, *attack, action.end_tick);
	// the others only take their time
	return false;
}

bool Characters::act(Character& character, Walk& walk)
{
	const float speed = walk.runs ? character.running_speed : character.source.walking_speed;
	// a step may not go past a corner
	const float corner_distance = std::max(speed * seconds_per_tick, character.source.flies ? character.source.radius : 0.05f);
	const glm::vec3 last = walk.destinations.back();
	if (get_distance(character, last) <= walk.tolerance && std::abs(character.state.position.z - last.z) < character.source.height && walk.next_destination + 1 >= walk.destinations.size()) return true;
	while (true)
	{
		if (walk.next_corner < walk.corners.size())
		{
			if (get_distance(character, walk.corners[walk.next_corner]) > corner_distance) break;
			walk.next_corner++;
			continue;
		}
		if (!walk.corners.empty()) walk.next_destination++;
		if (walk.next_destination >= walk.destinations.size()) return true;
		const glm::vec3 destination = walk.destinations[walk.next_destination];
		walk.corners = character.source.flies ? std::vector{destination} : navigation.find_path(character.state.position, destination);
		// where there is no way, it still tries
		if (walk.corners.empty()) walk.corners.push_back(destination);
		walk.next_corner = 0;
	}
	step(character, walk.corners[walk.next_corner], speed);
	return false;
}

bool Characters::act(Character& character, const Turn& turn)
{
	constexpr float max_error = 0.02f;
	const float change = get_turn(character.state.yaw, turn.yaw);
	const float max_change = turn_speed * seconds_per_tick;
	character.state.yaw = std::remainder(character.state.yaw + std::clamp(change, -max_change, max_change), 2.0f * std::numbers::pi_v<float>);
	return std::abs(get_turn(character.state.yaw, turn.yaw)) < max_error;
}

bool Characters::act(Character& character, Follow& follow)
{
	const std::optional<glm::vec3> target = find_position(follow.target);
	if (!target) return true;
	const float distance = glm::distance(*target, character.state.position);
	if (distance > follow.abandon_distance) return true;
	if (distance <= follow.min_distance)
	{
		follow.chase = {};
		return follow.ends;
	}
	chase(character, follow.chase, *target, distance > follow.max_distance ? character.running_speed : character.source.walking_speed);
	return false;
}

void Characters::chase(Character& character, Chase& chase, glm::vec3 target, float speed)
{
	constexpr double search_interval = 0.5;
	if (tick_count >= chase.next_search_tick)
	{
		chase.corners = character.source.flies ? std::vector{target} : navigation.find_path(character.state.position, target);
		chase.next_corner = 0;
		chase.next_search_tick = get_tick_in(search_interval);
	}
	while (chase.next_corner < chase.corners.size() && get_distance(character, chase.corners[chase.next_corner]) <= std::max(speed * seconds_per_tick, 0.05f)) chase.next_corner++;
	if (chase.next_corner < chase.corners.size()) step(character, chase.corners[chase.next_corner], speed);
}

void Characters::step(Character& character, glm::vec3 destination, float speed)
{
	CharacterState& state = character.state;
	const glm::vec3 straight = destination - state.position;
	const glm::vec3 way = character.source.flies ? find_free_way(character, straight, speed) : straight;
	const float distance = glm::length(glm::vec2(way));
	const float max_turn = turn_speed * seconds_per_tick;
	if (distance > 1.0e-4f) state.yaw = std::remainder(state.yaw + std::clamp(get_turn(state.yaw, get_yaw(way)), -max_turn, max_turn), 2.0f * std::numbers::pi_v<float>);
	// it turns before it goes, instead of sliding sideways
	const float facing = distance > 1.0e-4f ? std::cos(get_turn(state.yaw, get_yaw(way))) : 1.0f;
	const float length = std::min(speed * std::max(facing, 0.0f) * seconds_per_tick, character.source.flies ? glm::length(way) : distance);
	if (length <= 0.0f) return;
	state.speed = length / seconds_per_tick;
	if (character.source.flies)
	{
		state.position += glm::normalize(way) * length;
		return;
	}
	// the height changes in step with the way, and then the ground tells exactly
	state.position += glm::vec3(glm::vec2(way) / distance * length, way.z * length / distance);
	put_on_ground(character, 0.6f, 1.2f);
}

float Characters::get_distance(const Character& character, glm::vec3 destination)
{
	return character.source.flies ? glm::distance(character.state.position, destination) : get_horizontal_distance(character.state.position, destination);
}

float Characters::find_free_distance(const Character& character, glm::vec3 direction, float max_distance) const
{
	const float radius = std::clamp(character.source.radius, 0.3f, 2.0f);
	const glm::vec3 middle = character.state.position + glm::vec3(0.0f, 0.0f, std::max(character.source.height * 0.5f, radius));
	return collision.cast_sphere(middle, radius, direction, max_distance).value_or(max_distance);
}

glm::vec3 Characters::find_free_way(const Character& character, glm::vec3 way, float speed) const
{
	const float length = glm::length(way);
	// it looks a second ahead, but not behind its destination
	const float needed = std::min(length - character.source.radius, std::max(speed, 2.0f));
	if (needed <= 0.0f) return way;
	const glm::vec3 direction = way / length;
	float best_distance = find_free_distance(character, direction, needed);
	if (best_distance >= needed) return way;
	glm::vec3 best = direction;
	const glm::vec3 side = std::abs(direction.z) < 0.99f ? glm::normalize(glm::cross(direction, glm::vec3(0.0f, 0.0f, 1.0f))) : glm::vec3(1.0f, 0.0f, 0.0f);
	const glm::vec3 above = glm::cross(side, direction);
	for (const float angle : {0.8f, 1.6f, 2.4f})
	{
		for (const glm::vec3 turned : {above, side, -side, -above})
		{
			const glm::vec3 candidate = glm::normalize(direction * std::cos(angle) + turned * std::sin(angle));
			const float distance = find_free_distance(character, candidate, needed);
			if (distance >= needed) return candidate * length;
			if (distance <= best_distance) continue;
			best = candidate;
			best_distance = distance;
		}
	}
	// some begin within something, and have to get out of it
	constexpr float min_distance = 0.05f;
	return best_distance > min_distance ? best * length : way;
}

ScriptHost::Result Characters::begin_flight(const std::function<glm::vec3()>& choose_place, double seconds, bool runs)
{
	const Character& character = get_current();
	// whoever stands on the ground doesn't know how
	if (!character.source.flies || character.source.is_fixed) return begin({.task = Wait(), .end_tick = tick_count + 1});
	constexpr int max_attempts = 6;
	glm::vec3 best = character.state.position;
	float best_part = 0.0f;
	for (int i = 0; i < max_attempts && best_part < 1.0f; i++)
	{
		const glm::vec3 way = choose_place() - character.state.position;
		const float length = glm::length(way);
		if (length < 1.0f) continue;
		const float distance = find_free_distance(character, way / length, length);
		if (distance / length <= best_part) continue;
		best_part = distance / length;
		best = character.state.position + way * best_part;
	}
	return begin_walk({best}, std::max(character.source.radius, close_enough), seconds, runs);
}

void Characters::fall(Character& character) const
{
	constexpr float falling_speed = 18.0f;
	if (!character.source.flies || character.source.is_fixed || !character.state.is_on_stage) return;
	constexpr float margin = 0.5f;
	constexpr float length = falling_speed * seconds_per_tick;
	glm::vec3& position = character.state.position;
	if (position.z < collision.get_lowest_height()) return;
	const std::optional<float> ground = collision.cast_ray(position + glm::vec3(0.0f, 0.0f, margin), glm::vec3(0.0f, 0.0f, -1.0f), margin + length);
	position.z -= ground ? *ground - margin : length;
}

void Characters::put_on_ground(Character& character, float max_height, float max_depth) const
{
	if (character.source.is_fixed || character.source.flies) return;
	glm::vec3& position = character.state.position;
	const std::optional<float> depth = collision.cast_ray(position + glm::vec3(0.0f, 0.0f, max_height), glm::vec3(0.0f, 0.0f, -1.0f), max_height + max_depth);
	if (depth) position.z += max_height - *depth;
}

Characters::Character* Characters::find(CharacterId id)
{
	const std::size_t index = std::size_t(id - first_character_id);
	return id >= first_character_id && index < characters.size() ? &characters[index] : nullptr;
}

const Characters::Character* Characters::find(CharacterId id) const
{
	const std::size_t index = std::size_t(id - first_character_id);
	return id >= first_character_id && index < characters.size() ? &characters[index] : nullptr;
}

std::optional<glm::vec3> Characters::find_position(CharacterId id) const
{
	if (id >= 0 && std::size_t(id) < players.size()) return players[std::size_t(id)].position;
	const Character* const character = find(id);
	return character ? std::optional(character->state.position) : std::nullopt;
}

const world::Point* Characters::find_point(const std::string& name) const
{
	const auto point = points.find(formats::to_lower(name));
	return point == points.end() ? nullptr : &point->second;
}

CharacterId Characters::find_nearest_player(glm::vec3 position) const
{
	const auto nearest = std::ranges::min_element(players, {}, [&](const PlayerBody& player) { return glm::distance(player.position, position); });
	return nearest == players.end() ? no_character : CharacterId(nearest - players.begin());
}

uint64_t Characters::get_tick_in(double seconds) const
{
	return tick_count + uint64_t(std::ceil(std::clamp(seconds, 0.0, max_action_seconds) * double(ticks_per_second)));
}

ScriptHost::Result Characters::begin(Action action)
{
	get_current().action = std::move(action);
	return {.values = {}, .waits = true};
}

ScriptHost::Result Characters::rest()
{
	return begin({.task = Wait(), .end_tick = get_tick_in(rest_seconds)});
}

Characters::Action Characters::make_walk(std::vector<glm::vec3> destinations, float tolerance, double seconds, bool runs) const
{
	return {.task = Walk{.destinations = std::move(destinations), .tolerance = tolerance, .runs = runs}, .end_tick = get_tick_in(seconds)};
}

ScriptHost::Result Characters::begin_walk(std::vector<glm::vec3> destinations, float tolerance, double seconds, bool runs)
{
	return begin(make_walk(std::move(destinations), tolerance, seconds, runs));
}

ScriptHost::Result Characters::begin_turn(glm::vec3 position)
{
	constexpr double max_seconds = 2.0;
	const CharacterState& state = get_current().state;
	const glm::vec3 way = position - state.position;
	return begin({.task = Turn{.yaw = glm::length(glm::vec2(way)) > 0.01f ? get_yaw(way) : state.yaw}, .end_tick = get_tick_in(max_seconds)});
}

// The paths are circles: from the last node, it goes on with the first one.
ScriptHost::Result Characters::begin_path(const std::string& name, std::size_t first, std::size_t last, double seconds)
{
	constexpr float tolerance = 0.1f;
	const auto path = paths.find(formats::to_lower(name));
	if (path == paths.end() || path->second.waypoints.empty()) throw std::runtime_error(std::format("there is no path {}", name));
	const std::vector<world::Path::Waypoint>& waypoints = path->second.waypoints;
	std::vector<glm::vec3> destinations;
	for (std::size_t node = first % waypoints.size();; node = (node + 1) % waypoints.size())
	{
		destinations.push_back(waypoints[node].position);
		if (node == last % waypoints.size()) break;
	}
	get_current().path = Path{.name = name, .node = last % waypoints.size()};
	return begin_walk(std::move(destinations), tolerance, seconds, false);
}

void Characters::add_functions()
{
	const auto add = [this](const char* name, ScriptHost::Function function) { scripts.set_function(name, std::move(function)); };
	const auto wait = [this](Arguments arguments) { return begin({.task = Wait(), .end_tick = std::max(get_tick_in(get_number(arguments, 0)), tick_count + 1)}); };
	for (const char* const name : {"Wait", "WaitSeconds", "WaitSecond"}) add(name, wait);
	add("PlayAnimation", [this](Arguments arguments)
	{
		Character& character = get_current();
		const std::string name = formats::to_lower(get_text(arguments, 0));
		const float time = get_animation_time(character, name);
		// it doesn't have all that the scripts ask for
		if (time <= 0.0f) return rest();
		character.state.animation = name;
		character.state.animation_tick = tick_count;
		return begin({.task = Animate(), .end_tick = std::max(get_tick_in(double(time)), tick_count + 1)});
	});
	add("RegisterEventHandler", [this](Arguments arguments)
	{
		get_current().wanted_events.push_back(std::format("Event{}_{}", get_text(arguments, 0), get_number(arguments, 1) != 0.0 ? "True" : "False"));
		return ScriptHost::Result();
	});
	add("TriggerEvent", [this](Arguments arguments)
	{
		const std::string name = get_text(arguments, 0);
		const bool value = get_number(arguments, 1) != 0.0;
		// whoever runs the game tells it to the story and to all characters
		reports.push_back({.kind = Report::Kind::Event, .character = std::size_t(current - first_character_id), .text = name, .value = value});
		return ScriptHost::Result();
	});
	add("UpdateWhenCulled", [this](Arguments)
	{
		get_current().is_always_awake = true;
		return ScriptHost::Result();
	});
	add("SetRunningSpeed", [this](Arguments arguments)
	{
		get_current().running_speed = float(std::clamp(get_number(arguments, 0), 0.1, 50.0));
		return ScriptHost::Result();
	});
	add("Die", [this](Arguments)
	{
		kill(std::size_t(current - first_character_id), no_character);
		return begin({.task = Wait(), .end_tick = 0});
	});
	// what is loaded is always there
	for (const char* const name : {"LoadAnimation", "LoadSkill", "DebugPrintString", "DebugPrintNumber"}) add(name, [](Arguments) { return ScriptHost::Result(); });
	add("StartDialog", [this](Arguments arguments)
	{
		reports.push_back({.kind = Report::Kind::Dialog, .character = std::size_t(current - first_character_id), .text = get_text(arguments, 0)});
		return begin({.task = Wait(), .end_tick = tick_count + 1});
	});
	// what isn't there yet; the scripts rely on that it takes time
	const auto pause = [this](Arguments) { return begin({.task = Wait(), .end_tick = tick_count + 1}); };
	for (const char* const name : {"Hide", "Defend", "PostHandled"}) add(name, pause);
	for (const char* const name : {"SetCombatMode", "RegisterPostHandler", "SetSassanTriggerIndex"}) add(name, [](Arguments) { return ScriptHost::Result(); });
	// whatever comes after that in the function isn't run anymore
	add("EventHandled", [this](Arguments)
	{
		get_current().has_handled_event = get_current().is_handling_event;
		return begin({.task = Wait(), .end_tick = tick_count + 1});
	});
}

void Characters::add_variable_functions()
{
	const auto add = [this](const char* name, ScriptHost::Function function) { scripts.set_function(name, std::move(function)); };
	const auto get_variable = [this](Arguments arguments) -> Variable&
	{
		const double handle = get_number(arguments, 0);
		if (handle < 0.0 || handle >= double(variables.size()) || !variables[std::size_t(handle)].is_used) throw std::runtime_error("there is no such variable");
		return variables[std::size_t(handle)];
	};
	add("CreateVar", [this](Arguments arguments)
	{
		constexpr double text_type = 2.0;
		constexpr double position_type = 3.0;
		const CharacterId owner = get_id(arguments, 1);
		const double type = get_number(arguments, 2);
		const std::string name = get_text(arguments, 3);
		std::vector<ScriptValue> values(type == position_type ? 3 : 1, type == text_type ? ScriptValue(std::string()) : ScriptValue(0.0));
		const auto [index, is_new] = variable_indices.try_emplace(get_variable_key(owner, name), variables.size());
		if (is_new) variables.push_back({.owner = owner, .name = name, .values = std::move(values)});
		else variables[index->second] = {.owner = owner, .name = name, .values = std::move(values)};
		return give(double(index->second));
	});
	add("GetVarHandle", [this](Arguments arguments)
	{
		// some scripts have lines outside of all functions, where nobody owns anything
		if (arguments.size() < 2 || !std::holds_alternative<double>(arguments[1])) return give(-1.0);
		const auto index = variable_indices.find(get_variable_key(get_id(arguments, 1), get_text(arguments, 2)));
		return give(index == variable_indices.end() || !variables[index->second].is_used ? -1.0 : double(index->second));
	});
	// It can be created again, but only with the same name, so the handles stay valid.
	add("DestroyVar", [get_variable](Arguments arguments)
	{
		get_variable(arguments).is_used = false;
		return ScriptHost::Result();
	});
	add("SetVar", [get_variable](Arguments arguments)
	{
		Variable& variable = get_variable(arguments);
		if (arguments.size() != variable.values.size() + 1) throw std::runtime_error("the variable has another count of values");
		variable.values.assign(arguments.begin() + 1, arguments.end());
		return ScriptHost::Result();
	});
	add("GetVar", [get_variable](Arguments arguments) { return ScriptHost::Result{.values = get_variable(arguments).values}; });
	add("GiveRandomNumber", [this](Arguments arguments) { return give(double(random.next_int(int(std::clamp(get_number(arguments, 0), -1.0e9, 1.0e9)), int(std::clamp(get_number(arguments, 1), -1.0e9, 1.0e9))))); });
	add("GiveTime", [this](Arguments) { return give(double(tick_count) / double(ticks_per_second)); });
}

void Characters::add_movement_functions()
{
	const auto add = [this](const char* name, ScriptHost::Function function) { scripts.set_function(name, std::move(function)); };
	const auto teleport = [this](glm::vec3 position)
	{
		Character& character = get_current();
		character.state.position = position;
		put_on_ground(character, 1.0f, 2.0f);
		return ScriptHost::Result();
	};
	for (const auto& [name, runs] : {std::pair("WalkToPosition", false), std::pair("RunToPosition", true)}) add(name, [this, runs](Arguments arguments) { return begin_walk({get_position(arguments, 0)}, close_enough, get_number(arguments, 3), runs); });
	for (const auto& [name, runs] : {std::pair("WalkToTrigger", false), std::pair("RunToTrigger", true)}) add(name, [this, runs](Arguments arguments)
	{
		const world::Point* const point = find_point(get_text(arguments, 0));
		return point ? begin_walk({point->position}, std::max(float(get_number(arguments, 1)), close_enough), get_number(arguments, 2), runs) : rest();
	});
	add("TeleportToPosition", [teleport](Arguments arguments) { return teleport(get_position(arguments, 0)); });
	add("TeleportToTrigger", [this, teleport](Arguments arguments)
	{
		const world::Point* const point = find_point(get_text(arguments, 0));
		return point ? teleport(point->position) : ScriptHost::Result();
	});
	add("TeleportToTriggerWithTolerance", [this, teleport](Arguments arguments)
	{
		const world::Point* const point = find_point(get_text(arguments, 0));
		return point && double(glm::distance(point->position, get_current().state.position)) > get_number(arguments, 1) ? teleport(point->position) : ScriptHost::Result();
	});
	add("GivePathNode", [this](Arguments arguments)
	{
		const std::string name = get_text(arguments, 0);
		const std::string node = formats::to_lower(get_text(arguments, 1));
		const auto path = paths.find(formats::to_lower(name));
		if (path == paths.end()) throw std::runtime_error(std::format("there is no path {}", name));
		const auto waypoint = std::ranges::find_if(path->second.waypoints, [&](const world::Path::Waypoint& candidate) { return formats::to_lower(candidate.name) == node; });
		return give(waypoint == path->second.waypoints.end() ? 0.0 : double(waypoint - path->second.waypoints.begin()));
	});
	add("StartPath", [this](Arguments arguments)
	{
		const std::string name = get_text(arguments, 0);
		const auto path = paths.find(formats::to_lower(name));
		const double count = path == paths.end() ? 1.0 : double(std::max<std::size_t>(path->second.waypoints.size(), 1));
		// negative ones count from the end
		const auto get_node = [&](std::size_t index) { return std::size_t(std::fmod(std::fmod(std::floor(get_number(arguments, index)), count) + count, count)); };
		return begin_path(name, get_node(1), get_node(2), get_number(arguments, 3));
	});
	add("ContinuePath", [this](Arguments arguments)
	{
		const std::optional<Path> path = get_current().path;
		if (!path) throw std::runtime_error("there is no path to continue");
		const std::size_t steps = std::size_t(std::clamp(get_number(arguments, 0), 1.0, 1000.0));
		return begin_path(path->name, path->node + 1, path->node + steps, get_number(arguments, 1));
	});
	add("Wander", [this](Arguments arguments)
	{
		const CharacterState& state = get_current().state;
		const float distance = float(std::clamp(get_number(arguments, 0), 0.0, 100.0));
		const float angle = random.next_float() * 2.0f * std::numbers::pi_v<float>;
		const glm::vec3 wish = state.position + glm::vec3(std::sin(angle), std::cos(angle), 0.0f) * distance;
		const std::optional<glm::vec3> ground = navigation.find_ground(wish, distance * 0.5f + 0.5f);
		// at the usual speed, that is more than enough
		return begin_walk({ground.value_or(state.position)}, close_enough, double(distance) * 2.0 + 1.0, false);
	});
	add("FlyAwayInRandomDirection", [this](Arguments arguments)
	{
		const float distance = float(std::clamp(get_number(arguments, 0), 0.0, 500.0));
		return begin_flight([&]
		{
			constexpr float max_slope = 0.3f;
			const float angle = random.next_float() * 2.0f * std::numbers::pi_v<float>;
			const float slope = (random.next_float() * 2.0f - 1.0f) * max_slope;
			return get_current().state.position + glm::vec3(std::sin(angle), std::cos(angle), slope) * distance;
		}, get_number(arguments, 1), false);
	});
	// to another place that is neither too near nor too far away from somebody
	add("FlyToNewSpotInSafeZone", [this](Arguments arguments)
	{
		const std::optional<glm::vec3> center = find_position(get_id(arguments, 0));
		if (!center) return rest();
		const float min_distance = float(std::clamp(get_number(arguments, 1), 0.0, 1000.0));
		const float max_distance = std::max(float(std::clamp(get_number(arguments, 2), 0.0, 1000.0)), min_distance);
		return begin_flight([&]
		{
			constexpr float max_turn = 1.2f;
			constexpr float min_slope = -0.1f;
			constexpr float max_slope = 0.5f;
			// not further than needed
			constexpr float usual_part = 0.3f;
			const float angle = get_yaw(get_current().state.position - *center) + (random.next_float() * 2.0f - 1.0f) * max_turn;
			const float slope = min_slope + random.next_float() * (max_slope - min_slope);
			const float distance = min_distance + (max_distance - min_distance) * random.next_float() * usual_part;
			return *center + glm::normalize(glm::vec3(std::sin(angle), std::cos(angle), slope)) * distance;
		}, get_number(arguments, 3), true);
	});
	add("Flee", [this](Arguments arguments)
	{
		const CharacterState& state = get_current().state;
		const CharacterId enemy = get_current().enemy;
		const std::optional<glm::vec3> threat = find_position(enemy == no_character ? find_nearest_player(state.position) : enemy);
		const float distance = float(std::clamp(get_number(arguments, 0), 0.0, 100.0));
		const glm::vec2 way = threat ? glm::vec2(state.position - *threat) : glm::vec2(0.0f);
		const glm::vec2 direction = glm::length(way) > 0.01f ? glm::normalize(way) : glm::vec2(std::sin(state.yaw), std::cos(state.yaw));
		const std::optional<glm::vec3> ground = navigation.find_ground(state.position + glm::vec3(direction * distance, 0.0f), distance * 0.5f + 0.5f);
		return begin_walk({ground.value_or(state.position)}, close_enough, get_number(arguments, 1), true);
	});
	add("Follow", [this](Arguments arguments)
	{
		constexpr double usual_seconds = 5.0;
		const double seconds = get_number(arguments, 4, usual_seconds);
		return begin({.task = Follow{.target = get_id(arguments, 0), .min_distance = float(get_number(arguments, 1)), .max_distance = float(get_number(arguments, 2)), .abandon_distance = float(get_number(arguments, 3))}, .end_tick = std::max(get_tick_in(seconds > 0.0 ? seconds : usual_seconds), tick_count + 1)});
	});
	add("LookAtCharacter", [this](Arguments arguments) { return begin_turn(find_position(get_id(arguments, 0)).value_or(get_current().state.position)); });
	add("LookAtTrigger", [this](Arguments arguments)
	{
		const world::Point* const point = find_point(get_text(arguments, 0));
		return point ? begin_turn(point->position) : rest();
	});
	add("LookAtTriggerDirection", [this](Arguments arguments)
	{
		const world::Point* const point = find_point(get_text(arguments, 0));
		return point ? begin_turn(get_current().state.position + point->direction) : rest();
	});
	add("LookAtCoordinates", [this](Arguments arguments) { return begin_turn(get_position(arguments, 0)); });
	// 0 is against the second axis
	add("LookAtAngle", [this](Arguments arguments)
	{
		const float yaw = glm::radians(float(std::fmod(get_number(arguments, 0), 360.0))) - std::numbers::pi_v<float>;
		return begin_turn(get_current().state.position + glm::vec3(std::sin(yaw), std::cos(yaw), 0.0f));
	});
	add("ResetStartPosition", [this](Arguments)
	{
		const auto index = variable_indices.find(get_variable_key(current, "StartPos"));
		if (index != variable_indices.end()) variables[index->second].values = give(get_current().state.position).values;
		return ScriptHost::Result();
	});
}

void Characters::add_question_functions()
{
	const auto add = [this](const char* name, ScriptHost::Function function) { scripts.set_function(name, std::move(function)); };
	const auto get_distance = [this](CharacterId id, std::optional<glm::vec3> position)
	{
		const std::optional<glm::vec3> own = find_position(id);
		return give(own && position ? double(glm::distance(*own, *position)) : very_far);
	};
	add("GivePlayer", [this](Arguments) { return give(double(find_nearest_player(get_current().state.position))); });
	add("GiveCharacter", [this](Arguments arguments)
	{
		const auto id = ids.find(formats::to_lower(get_text(arguments, 0)));
		return give(double(id == ids.end() ? no_character : id->second));
	});
	add("GiveClosestFriend", [this](Arguments)
	{
		const Character& own = get_current();
		CharacterId nearest = no_character;
		float distance = own.source.sight;
		for (std::size_t i = 0; i < characters.size(); i++)
		{
			const float other_distance = glm::distance(own.state.position, characters[i].state.position);
			if (&characters[i] == &own || characters[i].state.is_dead || !characters[i].state.is_on_stage || characters[i].source.faction != own.source.faction || other_distance >= distance) continue;
			distance = other_distance;
			nearest = to_id(i);
		}
		return give(double(nearest));
	});
	add("GivePosition", [this](Arguments) { return give(get_current().state.position); });
	add("GiveCharacterPosition", [this](Arguments arguments) { return give(find_position(get_id(arguments, 0)).value_or(glm::vec3(0.0f))); });
	add("GiveDistanceFromCharacterToCharacter", [this, get_distance](Arguments arguments) { return get_distance(get_id(arguments, 0), find_position(get_id(arguments, 1))); });
	add("GiveDistanceFromCharacterToPosition", [get_distance](Arguments arguments) { return get_distance(get_id(arguments, 0), get_position(arguments, 1)); });
	add("GiveDistanceFromCharacterToTrigger", [this, get_distance](Arguments arguments)
	{
		const world::Point* const point = find_point(get_text(arguments, 1));
		return get_distance(get_id(arguments, 0), point ? std::optional(point->position) : std::nullopt);
	});
	add("GiveSightRange", [this](Arguments) { return give(double(get_current().source.sight)); });
	add("IsDead", [this](Arguments arguments)
	{
		const Character* const character = find(get_id(arguments, 0));
		return give(character && character->state.is_dead);
	});
	add("IsActiveInRegion", [this](Arguments arguments) { return give(find(get_id(arguments, 0)) != nullptr); });
	add("GiveNumberSummoned", [](Arguments) { return give(0.0); });
	add("GiveCreatureSkillLevel", [this](Arguments arguments)
	{
		const std::vector<std::pair<std::string, world::SkillPower>>& powers = get_current().source.skill_powers;
		const double index = get_number(arguments, 0);
		return give(index >= 0.0 && index < double(powers.size()) ? double(powers[std::size_t(index)].second.level) : 1.0);
	});
	add("GetSassanTriggerIndex", [](Arguments) { return give(0.0); });
	add("CanFleeAgain", [](Arguments) { return give(true); });
	// the friends nearby
	add("GiveNPCList", [this](Arguments arguments)
	{
		const Character& own = get_current();
		const double range = get_number(arguments, 0);
		std::vector<double> friends;
		for (std::size_t i = 0; i < characters.size(); i++)
		{
			const Character& other = characters[i];
			if (&other != &own && !other.state.is_dead && other.state.is_on_stage && other.source.faction == own.source.faction && double(glm::distance(own.state.position, other.state.position)) <= range) friends.push_back(double(to_id(i)));
		}
		scripts.set_list("NPCList", friends);
		return ScriptHost::Result();
	});
}
} // namespace sim
