// how the characters fight; the rest of the class is in characters.cpp
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <string_view>
#include <utility>

#include "formats/text.hpp"
#include "sim/characters.hpp"
#include "sim/script_values.hpp"
#include "sim/time.hpp"

namespace sim
{
namespace
{
// whoever thinks less of others attacks them
constexpr int max_hostile_attitude = 25;
constexpr double memory_seconds = 8.0;
constexpr float help_distance = 12.0f;
// how many can attack somebody at once, from rpgstats_formulas.xml
constexpr int max_slots = 10;
constexpr float player_radius = 0.32f;
constexpr float player_height = 1.8f;
constexpr float dragon_radius = 1.7f;
constexpr float dragon_height = 3.4f;
// of the arms and the weapon, without the bodies
constexpr float reach = 1.3f;
// one may step back a bit, but not much
constexpr float blow_margin = 0.6f;
constexpr float max_blow_angle = 1.2f;
constexpr float max_blow_height = 2.5f;
constexpr float arrow_speed = 32.0f;
constexpr float spell_speed = 18.0f;
constexpr double projectile_seconds = 3.0;
constexpr float projectile_radius = 0.15f;
// weaker blows don't stop anybody
constexpr float stagger_part = 0.08f;
constexpr double stagger_pause = 3.0;
constexpr float healed_part = 0.3f;
// where players shoot from, as a part of the height
constexpr float shoulder_part = 0.75f;

float get_distance_to_line(glm::vec3 point, glm::vec3 start, glm::vec3 end)
{
	const glm::vec3 line = end - start;
	const float square = glm::dot(line, line);
	const float part = square > 0.0f ? std::clamp(glm::dot(point - start, line) / square, 0.0f, 1.0f) : 0.0f;
	return glm::distance(point, start + line * part);
}
} // namespace

std::size_t Characters::get_faction_index(const std::string& name)
{
	const std::string key = formats::to_lower(name);
	const auto found = std::ranges::find(faction_names, key);
	if (found != faction_names.end()) return std::size_t(found - faction_names.begin());
	faction_names.push_back(key);
	return faction_names.size() - 1;
}

void Characters::remember_attitudes()
{
	if (faction_attitudes.size() == faction_names.size()) return;
	faction_attitudes.assign(faction_names.size(), std::vector<int>(faction_names.size()));
	for (std::size_t i = 0; i < faction_names.size(); i++)
	{
		for (std::size_t j = 0; j < faction_names.size(); j++) faction_attitudes[i][j] = factions.get_attitude(faction_names[i], faction_names[j]);
	}
}

void Characters::set_factions(world::Factions new_factions)
{
	factions = std::move(new_factions);
	faction_attitudes.clear();
}

void Characters::set_attitude(std::size_t character, const std::string& faction, int attitude)
{
	characters.at(character).faction_attitudes.insert_or_assign(formats::to_lower(faction), attitude);
}

void Characters::set_attitude(std::size_t character, CharacterId other, int attitude)
{
	characters.at(character).character_attitudes.insert_or_assign(other, attitude);
}

void Characters::set_opinion(std::size_t character, const std::string& faction, int attitude)
{
	characters.at(character).faction_opinions.insert_or_assign(formats::to_lower(faction), attitude);
}

void Characters::set_can_attack(std::size_t character, bool can_attack)
{
	characters.at(character).can_attack = can_attack;
	if (!can_attack && characters.at(character).mood == Mood::Fighting) end_fight(characters.at(character));
}

void Characters::set_summoned(std::size_t character, bool is_summoned)
{
	characters.at(character).is_summoned = is_summoned;
}

void Characters::set_can_be_attacked(std::size_t character, bool can_be_attacked)
{
	characters.at(character).can_be_attacked = can_be_attacked;
}

void Characters::set_can_be_hurt(std::size_t character, bool can_be_hurt)
{
	characters.at(character).can_be_hurt = can_be_hurt;
}

void Characters::set_can_die(std::size_t character, bool can_die)
{
	characters.at(character).can_die = can_die;
}

void Characters::set_health(std::size_t index, float part)
{
	CharacterState& state = characters.at(index).state;
	if (!state.is_dead) state.health = std::max(state.max_health * std::clamp(part, 0.0f, 1.0f), 1.0f);
}

void Characters::set_player_fighter(std::size_t player, const rpg::Fighter& fighter)
{
	if (player_fighters.size() <= player) player_fighters.resize(player + 1);
	player_fighters[player] = fighter;
}

int Characters::get_attitude(CharacterId first, CharacterId second) const
{
	const Character* const own = find(first);
	const Character* const other = find(second);
	const std::size_t own_faction = own ? own->faction : 0;
	const std::size_t other_faction = other ? other->faction : 0;
	if (own)
	{
		const auto personal = own->character_attitudes.find(second);
		if (personal != own->character_attitudes.end()) return personal->second;
		for (const auto& [faction, attitude] : own->faction_attitudes)
		{
			if (factions.belongs_to(faction_names[other_faction], faction)) return attitude;
		}
	}
	if (other)
	{
		for (const auto& [faction, attitude] : other->faction_opinions)
		{
			if (factions.belongs_to(faction_names[own_faction], faction)) return attitude;
		}
	}
	if (std::max(own_faction, other_faction) < faction_attitudes.size()) return faction_attitudes[own_faction][other_faction];
	return factions.get_attitude(faction_names[own_faction], faction_names[other_faction]);
}

bool Characters::are_enemies(CharacterId first, CharacterId second) const
{
	// a dragon and buildings on the one side, those on the ground on the other
	const auto is_on_ground = [&](CharacterId id)
	{
		const Character* const character = find(id);
		return character ? !character->source.flies : !is_dragon(id);
	};
	const auto is_out_of_reach = [&](CharacterId high, CharacterId other)
	{
		const Character* const character = find(high);
		return (is_dragon(high) || (character && character->source.building)) && is_on_ground(other);
	};
	if (is_out_of_reach(first, second) || is_out_of_reach(second, first)) return false;
	// whoever serves the players has the same enemies
	if (serves_players(first)) first = 0;
	if (serves_players(second)) second = 0;
	if (first == second || (first < first_character_id && second < first_character_id)) return false;
	return get_attitude(first, second) < max_hostile_attitude || get_attitude(second, first) < max_hostile_attitude;
}

bool Characters::serves_players(CharacterId id) const
{
	const Character* const character = find(id);
	return character && (character->is_summoned || character->charm_end_tick > 0);
}

void Characters::charm(CharacterId victim, float seconds, std::size_t max_count)
{
	Character* const character = find(victim);
	if (!character || character->state.is_dead) return;
	std::vector<Character*> charmed;
	for (Character& other : characters)
	{
		if (&other != character && other.charm_end_tick > 0) charmed.push_back(&other);
	}
	std::ranges::sort(charmed, {}, &Character::charm_end_tick);
	for (std::size_t i = 0; i + max_count <= charmed.size(); i++) charmed[i]->charm_end_tick = tick_count;
	character->charm_end_tick = get_tick_in(double(seconds));
	character->enemy = no_character;
	character->mood = Mood::Calm;
	character->state.is_fighting = false;
	character->needs_new_run = true;
	effects.push_back({.name = "Charm_Impact", .position = character->state.position, .yaw = character->state.yaw, .carrier = victim});
}

bool Characters::is_alive(CharacterId id) const
{
	if (id >= 0 && std::size_t(id) < players.size()) return players[std::size_t(id)].can_be_attacked;
	const Character* const character = find(id);
	return character && !character->state.is_dead && character->state.is_on_stage;
}

bool Characters::can_be_target(CharacterId id) const
{
	const Character* const character = find(id);
	return is_alive(id) && (!character || character->can_be_attacked);
}

const rpg::Fighter* Characters::find_fighter(CharacterId id) const
{
	if (id >= 0 && std::size_t(id) < player_fighters.size()) return &player_fighters[std::size_t(id)];
	const Character* const character = find(id);
	return character ? &character->fighter : nullptr;
}

float Characters::get_radius(CharacterId id) const
{
	if (is_dragon(id)) return dragon_radius;
	const Character* const character = find(id);
	return character ? character->source.radius : player_radius;
}

float Characters::get_height(CharacterId id) const
{
	if (is_dragon(id)) return dragon_height;
	const Character* const character = find(id);
	return character ? character->source.height : player_height;
}

float Characters::find_yaw(CharacterId id) const
{
	if (id >= 0 && std::size_t(id) < players.size()) return players[std::size_t(id)].yaw;
	const Character* const character = find(id);
	return character ? character->state.yaw : 0.0f;
}

glm::vec3 Characters::find_eyes(CharacterId id) const
{
	constexpr float eye_part = 0.85f;
	// above everything of its own
	constexpr float margin = 0.5f;
	const Character* const character = find(id);
	return find_position(id).value_or(glm::vec3(0.0f)) + glm::vec3(0.0f, 0.0f, character && character->source.building ? get_height(id) + margin : get_height(id) * eye_part);
}

bool Characters::can_see(const Character& character, CharacterId other) const
{
	if (!find_position(other)) return false;
	const glm::vec3 eyes = find_eyes(to_id(std::size_t(&character - characters.data())));
	const glm::vec3 way = find_eyes(other) - eyes;
	const float distance = glm::length(way);
	return distance < 0.1f || !collision.cast_ray(eyes, way / distance, distance);
}

void Characters::tick_building(Character& character)
{
	tick_conditions(character);
	const world::FlightWeapon& weapon = character.source.flight_weapon;
	const world::Building& building = *character.source.building;
	CharacterState& state = character.state;
	if (state.is_dead || weapon.count == 0) return;
	if (tick_count >= character.next_search_tick)
	{
		constexpr double search_seconds = 0.25;
		character.enemy = find_enemy(character);
		state.is_fighting = character.enemy != no_character;
		character.next_search_tick = get_tick_in(search_seconds);
	}
	const std::optional<glm::vec3> target = character.enemy == no_character ? std::nullopt : find_middle(character.enemy);
	if (!target) return;
	const glm::vec3 turret = state.position + glm::vec3(0.0f, 0.0f, building.turret_height);
	const glm::vec3 way = *target - turret;
	const float yaw_error = get_turn(state.yaw, get_yaw(way));
	const float wanted_pitch = std::clamp(std::atan2(way.z, glm::length(glm::vec2(way))), building.min_pitch, building.max_pitch);
	const float max_turn = building.turn_speed * seconds_per_tick;
	const float max_pitch_change = building.pitch_speed * seconds_per_tick;
	if (building.turn_speed > 0.0f) state.yaw = std::remainder(state.yaw + std::clamp(yaw_error, -max_turn, max_turn), 2.0f * std::numbers::pi_v<float>);
	if (building.pitch_speed > 0.0f) state.pitch += std::clamp(wanted_pitch - state.pitch, -max_pitch_change, max_pitch_change);
	constexpr float max_error = 0.15f;
	const bool is_aiming = (building.turn_speed > 0.0f && std::abs(yaw_error) > max_error) || (building.pitch_speed > 0.0f && std::abs(wanted_pitch - state.pitch) > max_error);
	if (is_aiming || tick_count < character.rest_tick) return;
	character.rest_tick = get_tick_in(double(weapon.interval));
	// those without a weapon that turns shoot from their top
	glm::vec3 start = find_eyes(current);
	if (building.turn_speed > 0.0f)
	{
		const float forwards = building.muzzle.y * std::cos(state.pitch) - building.muzzle.z * std::sin(state.pitch);
		const float up = building.muzzle.y * std::sin(state.pitch) + building.muzzle.z * std::cos(state.pitch);
		start = turret + glm::vec3(std::sin(state.yaw) * forwards, std::cos(state.yaw) * forwards, up);
	}
	const Impact impact = make_shot(character, {.kind = Attack::Kind::Shot});
	if (!building.has_laser) return shoot_flight_weapon(character, start, *target - start, impact);
	effects.push_back({.name = "D_LTower_Beam", .position = start, .end = *target});
	if (!impact.end_look.empty()) effects.push_back({.name = impact.end_look, .position = *target});
	hit(current, character.enemy, {.kind = rpg::DamageKind::Magic, .strength = 0.0f, .extra_damage = weapon.damage});
}

CharacterId Characters::find_enemy(const Character& character) const
{
	const CharacterId own = to_id(std::size_t(&character - characters.data()));
	CharacterId nearest = no_character;
	float nearest_distance = character.source.sight;
	const auto consider = [&](CharacterId id)
	{
		const float distance = glm::distance(*find_position(id), character.state.position);
		// what is seen costs the most, so it comes last
		if (distance >= nearest_distance || !can_be_target(id) || !are_enemies(own, id) || !can_reach(character, id) || !can_see(character, id)) return;
		nearest = id;
		nearest_distance = distance;
	};
	for (std::size_t i = 0; i < players.size(); i++) consider(CharacterId(i));
	for (std::size_t i = 0; i < characters.size(); i++) consider(to_id(i));
	return nearest;
}

bool Characters::can_reach(const Character& character, CharacterId enemy) const
{
	if (!character.source.flies || character.source.flight_weapon.can_target_ground) return true;
	const Character* const other = find(enemy);
	return other ? other->source.flies : is_dragon(enemy);
}

bool Characters::has_room(const Character& character, CharacterId enemy) const
{
	int slots = character.source.combat.slots;
	for (const Character& other : characters)
	{
		if (&other != &character && other.mood == Mood::Fighting && other.enemy == enemy && other.is_primary && !other.state.is_dead) slots += other.source.combat.slots;
	}
	return slots <= max_slots;
}

void Characters::begin_fight(Character& character, CharacterId enemy)
{
	if (!character.can_attack || character.is_peaceful || character.state.is_dead || !character.is_initialized || !can_reach(character, enemy)) return;
	const bool is_new = character.mood != Mood::Fighting;
	character.enemy = enemy;
	character.enemy_tick = tick_count;
	character.mood = Mood::Fighting;
	character.state.is_fighting = true;
	if (!is_new) return;
	character.is_primary = has_room(character, enemy);
	character.needs_new_run = true;
}

void Characters::end_fight(Character& character)
{
	character.enemy = no_character;
	// those who serve the players don't have a place of their own
	character.mood = character.is_summoned ? Mood::Calm : Mood::Returning;
	character.state.is_fighting = false;
	character.needs_new_run = true;
}

void Characters::stop_fight(std::size_t index)
{
	Character& character = characters.at(index);
	if (character.mood == Mood::Fighting && !character.state.is_dead) end_fight(character);
}

void Characters::think(Character& character)
{
	if (character.mood == Mood::Returning || !character.can_attack || character.is_peaceful || !character.is_initialized) return;
	if (character.mood == Mood::Calm)
	{
		const CharacterId enemy = find_enemy(character);
		if (enemy == no_character) return;
		begin_fight(character, enemy);
		if (character.mood != Mood::Fighting) return;
		for (Character& other : characters)
		{
			if (&other == &character || other.mood != Mood::Calm || !other.state.is_on_stage || other.is_held || other.faction != character.faction) continue;
			if (glm::distance(other.state.position, character.state.position) < help_distance && are_enemies(to_id(std::size_t(&other - characters.data())), enemy)) begin_fight(other, enemy);
		}
		return;
	}
	const CharacterId own = to_id(std::size_t(&character - characters.data()));
	const bool is_valid = can_be_target(character.enemy) && are_enemies(own, character.enemy) && can_reach(character, character.enemy);
	if (is_valid && can_see(character, character.enemy)) character.enemy_tick = tick_count;
	if (!is_valid || tick_count > character.enemy_tick + uint64_t(memory_seconds * double(ticks_per_second)))
	{
		const CharacterId next = find_enemy(character);
		if (next == no_character) end_fight(character);
		else begin_fight(character, next);
		return;
	}
	if (!character.is_primary && has_room(character, character.enemy))
	{
		character.is_primary = true;
		character.needs_new_run = true;
	}
}

std::string Characters::find_variant(const Character& character, const std::string& name) const
{
	if (!character.animation_times) return {};
	const std::string for_weapon = name + "_" + character.source.weapon;
	if (!character.source.weapon.empty() && character.animation_times->contains(for_weapon)) return for_weapon;
	if (character.animation_times->contains(name)) return name;
	// those of skeletons with a bow end like that as well
	std::string for_bow = name + "_bow";
	return character.source.weapon.empty() && character.animation_times->contains(for_bow) ? for_bow : std::string();
}

std::string Characters::find_attack(const Character& character, Attack::Kind kind, bool runs_in, uint32_t choice) const
{
	switch (kind)
	{
		case Attack::Kind::Melee: break;
		case Attack::Kind::Shot:
			for (const char* const name : {"ranged_0", "ranged_01", "ranged_static_01"})
			{
				if (std::string animation = find_variant(character, name); !animation.empty()) return animation;
			}
			return {};
		case Attack::Kind::Healing:
			if (std::string animation = find_variant(character, "skill_cast_self"); !animation.empty()) return animation;
			return find_variant(character, "skill_cast_target");
		case Attack::Kind::Spell:
		case Attack::Kind::Gesture:
			if (std::string animation = find_variant(character, "skill_cast_target"); !animation.empty()) return animation;
			return find_variant(character, "skill_cast_self");
	}
	if (runs_in) return find_variant(character, "melee_forward_01");
	constexpr uint32_t count = 4;
	for (uint32_t i = 0; i < count; i++)
	{
		if (std::string animation = find_variant(character, std::format("melee_static_0{}", (choice + i) % count + 1)); !animation.empty()) return animation;
	}
	// whoever has a bow kicks
	if (std::string animation = find_variant(character, "melee_small_01"); !animation.empty()) return animation;
	return find_variant(character, "melee_forward_01");
}

void Characters::begin_attack(Character& character, Attack& attack, const std::string& animation, uint64_t& end_tick)
{
	// for those whose animations aren't known
	constexpr float usual_seconds = 1.0f;
	attack.has_begun = true;
	attack.start_tick = tick_count;
	attack.next_blow = 0;
	attack.facts = {.seconds = usual_seconds};
	if (!animation.empty() && character.animation_times) attack.facts = character.animation_times->at(animation);
	if (attack.kind == Attack::Kind::Spell || attack.kind == Attack::Kind::Healing) attack.facts.blows = attack.facts.casts;
	const world::FlightWeapon& weapon = character.source.flight_weapon;
	if (attack.kind == Attack::Kind::Shot && weapon.count > 0)
	{
		const float first = attack.facts.blows.empty() ? attack.facts.seconds * 0.5f : attack.facts.blows.front();
		attack.facts.blows.clear();
		for (int i = 0; i < weapon.count; i++) attack.facts.blows.push_back(first + float(i) * weapon.interval);
		attack.facts.seconds = std::max(attack.facts.seconds, attack.facts.blows.back());
	}
	if (attack.kind == Attack::Kind::Gesture) attack.facts.blows.clear();
	else if (attack.facts.blows.empty()) attack.facts.blows = {attack.facts.seconds * 0.5f};
	character.state.animation = animation;
	character.state.animation_tick = tick_count;
	// what has begun is finished
	end_tick = std::max(end_tick, get_tick_in(double(attack.facts.seconds)) + 1);
}

bool Characters::act(Character& character, SeekSight& seek)
{
	const std::optional<glm::vec3> target = find_position(seek.target);
	if (!target || !is_alive(seek.target) || can_see(character, seek.target)) return true;
	chase(character, seek.chase, *target, character.running_speed);
	return false;
}

bool Characters::act(Character& character, Attack& attack, uint64_t& end_tick)
{
	const CharacterId own = to_id(std::size_t(&character - characters.data()));
	const std::optional<glm::vec3> target = find_position(attack.target);
	const bool is_offensive = attack.kind == Attack::Kind::Melee || attack.kind == Attack::Kind::Shot || attack.kind == Attack::Kind::Spell;
	if (!attack.has_begun)
	{
		if (!target || !is_alive(attack.target) || (is_offensive && !can_be_target(attack.target))) return true;
		const float distance = get_distance(character, *target);
		const bool has_flight_weapon = attack.kind == Attack::Kind::Shot && character.source.flight_weapon.count > 0;
		const float range = has_flight_weapon ? character.source.flight_weapon.range : character.source.combat.range;
		const glm::vec3 way = *target - character.state.position;
		const auto is_facing = [&](float max_angle) { return distance < 0.1f || std::abs(get_turn(character.state.yaw, get_yaw(way))) < max_angle; };
		if (attack.kind == Attack::Kind::Melee)
		{
			const float strike_distance = character.source.radius + get_radius(attack.target) + reach;
			if (attack.runs_in && distance > strike_distance + 0.5f)
			{
				// it has to arrive when the weapon hits
				const std::string animation = find_attack(character, attack.kind, true, 0);
				if (!animation.empty() && !character.animation_times->at(animation).blows.empty())
				{
					const AnimationFacts& facts = character.animation_times->at(animation);
					float run = 0.0f;
					for (float time = 0.0f; time < facts.blows.front(); time += seconds_per_tick) run += std::max(facts.get_speed(time), 0.0f) * seconds_per_tick;
					if (distance < strike_distance + run && is_facing(0.3f) && can_see(character, attack.target))
					{
						begin_attack(character, attack, animation, end_tick);
						return false;
					}
				}
			}
			if (distance > strike_distance * 0.9f || std::abs(way.z) > max_blow_height)
			{
				chase(character, attack.chase, *target, character.running_speed);
				return false;
			}
		}
		else if (is_offensive && (distance > range || !can_see(character, attack.target)))
		{
			chase(character, attack.chase, *target, character.running_speed);
			return false;
		}
		if (attack.target != own && !is_facing(0.35f))
		{
			act(character, Turn{.yaw = get_yaw(way)});
			return false;
		}
		begin_attack(character, attack, find_attack(character, attack.kind, false, random.next()), end_tick);
	}
	const float seconds = float(tick_count - attack.start_tick) * seconds_per_tick;
	// it still aims until it strikes
	if (attack.next_blow == 0 && target && attack.target != own && get_horizontal_distance(*target, character.state.position) > 0.1f) act(character, Turn{.yaw = get_yaw(*target - character.state.position)});
	move_forwards(character, attack.facts.get_speed(seconds) * seconds_per_tick);
	while (attack.next_blow < attack.facts.blows.size() && seconds >= attack.facts.blows[attack.next_blow])
	{
		attack.next_blow++;
		if (!target) continue;
		const glm::vec3 hands = character.state.position + glm::vec3(0.0f, 0.0f, character.source.height * 0.7f);
		const glm::vec3 aim = *target + glm::vec3(0.0f, 0.0f, get_height(attack.target) * 0.6f) - hands;
		switch (attack.kind)
		{
			case Attack::Kind::Melee:
				if (can_be_target(attack.target) && get_horizontal_distance(*target, character.state.position) < character.source.radius + get_radius(attack.target) + reach + blow_margin && std::abs(target->z - character.state.position.z) < max_blow_height && std::abs(get_turn(character.state.yaw, get_yaw(*target - character.state.position))) < max_blow_angle) 
				{
					Impact impact{.kind = rpg::DamageKind::Melee, .strength = attack.strength};
					if (attack.power) impact.deadly_part = attack.power->deadly_part;
					constexpr float stun_seconds = 3.0f;
					if (attack.power && attack.power->stun_chance > 0.0f) impact.condition = Condition{.kind = Condition::Kind::Stunned, .seconds = stun_seconds, .chance = attack.power->stun_chance, .look = "Stunned"};
					hit(own, attack.target, impact);
				}
				break;
			case Attack::Kind::Shot:
				if (character.source.flight_weapon.count > 0) shoot_flight_weapon(character, hands, aim, make_shot(character, attack));
				else launch({.position = hands, .owner = own, .impact = make_shot(character, attack)}, aim);
				break;
			case Attack::Kind::Spell: launch({.position = hands, .owner = own, .impact = make_shot(character, attack), .explosion_radius = attack.power ? attack.power->radius : 0.0f}, aim); break;
			case Attack::Kind::Healing:
				if (attack.target >= 0 && attack.target < first_character_id) reports.push_back({.kind = Report::Kind::Healing, .victim = attack.target, .attacker = own, .blow = {.damage = healed_part}});
				else if (Character* const patient = find(attack.target); patient && !patient->state.is_dead) patient->state.health = std::min(patient->state.health + patient->state.max_health * healed_part, patient->state.max_health);
				break;
			case Attack::Kind::Gesture: break;
		}
	}
	return seconds >= attack.facts.seconds;
}

void Characters::move_forwards(Character& character, float distance)
{
	if (distance == 0.0f || character.source.is_fixed) return;
	CharacterState& state = character.state;
	const glm::vec3 direction = glm::vec3(std::sin(state.yaw), std::cos(state.yaw), 0.0f) * (distance < 0.0f ? -1.0f : 1.0f);
	const float length = std::abs(distance);
	// not into the enemy
	if (const std::optional<glm::vec3> enemy = find_position(character.enemy); enemy && distance > 0.0f && get_horizontal_distance(*enemy, state.position) < character.source.radius + get_radius(character.enemy) + 0.3f) return;
	const float radius = character.source.radius * 0.8f;
	if (collision.cast_sphere(state.position + glm::vec3(0.0f, 0.0f, std::max(character.source.height * 0.5f, radius + 0.5f)), radius, direction, length + 0.1f)) return;
	// and not over an edge
	if (!character.source.flies && !collision.cast_ray(state.position + direction * (length + radius) + glm::vec3(0.0f, 0.0f, 0.6f), glm::vec3(0.0f, 0.0f, -1.0f), 1.8f)) return;
	state.position += direction * length;
	put_on_ground(character, 0.6f, 1.2f);
}

void Characters::keep_apart(Character& character)
{
	constexpr float speed = 1.0f;
	if (character.source.is_fixed) return;
	for (const Character& other : characters)
	{
		if (&other == &character || other.state.is_dead || !other.state.is_on_stage || other.source.building || std::abs(other.state.position.z - character.state.position.z) > character.source.height) continue;
		const glm::vec2 way = glm::vec2(character.state.position - other.state.position);
		const float distance = glm::length(way);
		if (distance >= character.source.radius + other.source.radius) continue;
		// two at the same place go into different directions
		const glm::vec2 direction = distance > 0.01f ? way / distance : glm::vec2(std::sin(float(&character - characters.data())), std::cos(float(&character - characters.data())));
		const std::optional<glm::vec3> ground = navigation.find_ground(character.state.position + glm::vec3(direction * speed * seconds_per_tick, 0.0f), 0.5f);
		if (!ground) continue;
		character.state.position += glm::vec3(direction * speed * seconds_per_tick, 0.0f);
		put_on_ground(character, 0.6f, 1.2f);
	}
}

void Characters::shoot_flight_weapon(const Character& character, glm::vec3 start, glm::vec3 aim, const Impact& impact)
{
	const float length = glm::length(aim);
	if (length < 0.01f) return;
	const world::FlightWeapon& weapon = character.source.flight_weapon;
	const auto get_error = [&] { return (random.next_float() * 2.0f - 1.0f) * std::tan(glm::radians(std::clamp(weapon.deviation, 0.0f, 45.0f))) * 0.5f; };
	const glm::vec3 error(get_error(), get_error(), get_error());
	Impact fire = impact;
	fire.kind = rpg::DamageKind::Magic;
	fire.strength = 0.0f;
	fire.extra_damage = weapon.damage;
	const std::size_t count = projectiles.size();
	shoot_from(to_id(std::size_t(&character - characters.data())), start, aim / length + error, std::max(weapon.speed, 1.0f), fire, 0.0f);
	if (projectiles.size() > count) projectiles.back().end_tick = get_tick_in(double(weapon.seconds));
}

Impact Characters::make_shot(const Character& character, const Attack& attack)
{
	const world::Character::Effects& looks = character.source.effects;
	Impact impact{.kind = attack.kind == Attack::Kind::Spell ? rpg::DamageKind::Magic : rpg::DamageKind::Ranged, .strength = attack.strength, .flight_look = looks.spell, .end_look = looks.spell_impact};
	const auto set_looks = [&](const char* flight, const char* end)
	{
		impact.flight_look = flight;
		impact.end_look = end;
	};
	if (attack.kind == Attack::Kind::Spell)
	{
		if (attack.power) impact.extra_damage = attack.power->damage;
		// how much of a usual blow it does in all of its time
		constexpr float lasting_part = 0.6f;
		const float damage = float(character.fighter.magic_damage.min + character.fighter.magic_damage.max) / 2.0f * lasting_part;
		const auto burn = [&](float seconds, float chance, const char* look) { impact.condition = Condition{.kind = Condition::Kind::Burning, .seconds = seconds, .value = damage / seconds, .chance = chance, .look = look}; };
		if (attack.spell == "fireball" || attack.spell == "creature_fireball" || attack.spell == "firewall") burn(3.0f, 40.0f, "Burning");
		else if (attack.spell == "poison arrows") burn(6.0f, 100.0f, "Poisoned");
		else if (attack.spell == "stun arrows") impact.condition = Condition{.kind = Condition::Kind::Stunned, .seconds = 1.5f, .chance = 40.0f, .look = "Stunned"};
		if (attack.spell == "fireball" || attack.spell == "creature_fireball" || attack.spell == "firewall") set_looks("FireBall_Travel_Low", "FireBall_Impact");
		else if (attack.spell == "poison arrows") set_looks("Arrow_Poison_Fly", "Arrow_Poison_Impact");
		else if (attack.spell == "stun arrows") set_looks("Arrow_Stun_Fly", "Arrow_Stun_Impact");
		else if (attack.spell == "explosive arrows") set_looks("Arrow_Explosive_Fly", "Arrow_Explosive_Impact");
		else if (attack.spell == "splitting arrows") set_looks("Arrow_Fly", "Arrow_Impact");
	}
	else if (character.source.weapon == "bow" || looks.shot.empty()) set_looks("Arrow_Fly", "Arrow_Impact");
	else set_looks(looks.shot.c_str(), looks.shot_impact.c_str());
	return impact;
}

std::optional<rpg::Fighter> Characters::raise(CharacterId id, CharacterId opponent) const
{
	const Character* const character = find(id);
	const rpg::Fighter* const other = find_fighter(opponent);
	if (!character || !other || character->source.building || serves_players(id) || (find(opponent) && !serves_players(opponent)) || other->level <= character->fighter.level) return std::nullopt;
	return rpg::make_fighter(rpg::raise_level(character->source.combat, other->level));
}

void Characters::hit(CharacterId attacker, CharacterId victim, const Impact& impact)
{
	const rpg::Fighter* attacking = find_fighter(attacker);
	const rpg::Fighter* defending = find_fighter(victim);
	if (!attacking || !defending || !can_be_target(victim) || evades(victim)) return;
	// nobody is weaker than the player that it fights with
	const std::optional<rpg::Fighter> raised_attacker = raise(attacker, victim);
	const std::optional<rpg::Fighter> raised_victim = raise(victim, attacker);
	const auto get_middle = [](const rpg::Range& range) { return std::max(float(range.min + range.max) / 2.0f, 1.0f); };
	// for what isn't part of the usual damage
	const float damage_factor = raised_attacker ? std::max(get_middle(raised_attacker->magic_damage) / get_middle(attacking->magic_damage), 1.0f) : 1.0f;
	// the health that it has is worth so much more
	const float health_factor = raised_victim ? raised_victim->max_health / std::max(defending->max_health, 1.0f) : 1.0f;
	if (raised_attacker) attacking = &*raised_attacker;
	if (raised_victim) defending = &*raised_victim;
	if (impact.kind == rpg::DamageKind::Melee && random.next_float() * 100.0f < defending->evasion) return;
	Character* const character = find(victim);
	// others have no weaker values than their own
	const auto get_weakness = [&](CharacterId id)
	{
		const Character* const other = find(id);
		float weakness = 0.0f;
		if (!other) return weakness;
		for (const Character::ActiveCondition& active : other->conditions) weakness += active.condition.kind == Condition::Kind::Weak ? active.condition.value : 0.0f;
		return weakness;
	};
	rpg::Fighter weakened = *defending;
	const int weakness = int(get_weakness(victim));
	weakened.armor = {.melee = weakened.armor.melee - weakness, .ranged = weakened.armor.ranged - weakness, .magic = weakened.armor.magic - weakness};
	rpg::Blow blow;
	if (impact.strength > 0.0f || impact.extra_damage > 0.0f) blow = rpg::roll_blow(*attacking, weakened, impact.kind, impact.strength, random, impact.extra_damage * damage_factor - get_weakness(attacker));
	const float toughness = character ? character->strength * health_factor : 1.0f;
	std::optional<Condition> condition = impact.condition;
	if (condition && condition->kind == Condition::Kind::Burning) condition->value *= damage_factor / health_factor;
	const bool is_deadly = character && character->can_be_hurt && character->can_die && character->state.health < character->state.max_health * impact.deadly_part;
	if (is_deadly) blow = {.damage = std::max(character->state.health * toughness, blow.damage), .is_critical = true};
	reports.push_back({.kind = Report::Kind::Blow, .victim = victim, .attacker = attacker, .blow = blow});
	if (!character)
	{
		if (condition && random.next_float() * 100.0f < condition->chance) reports.push_back({.kind = Report::Kind::Condition, .victim = victim, .attacker = attacker, .condition = condition});
		return;
	}
	if (character->can_be_hurt) character->state.health = std::max(character->state.health - blow.damage / toughness, character->can_die ? 0.0f : 1.0f);
	if (character->state.health <= 0.0f) return kill(std::size_t(victim - first_character_id), attacker);
	const bool is_unnoticed = impact.kind == rpg::DamageKind::Ranged && random.next_float() * 100.0f < attacking->stealth;
	if (character->mood != Mood::Fighting && !character->is_held && !is_unnoticed) begin_fight(*character, attacker);
	if (condition) add_condition(attacker, victim, *condition);
	const bool is_knocked_down = random.next_float() * 100.0f < impact.knockdown_chance;
	if (is_knocked_down) return stagger(*character, "hit_knockdown");
	if (tick_count >= character->next_stagger_tick && (blow.damage / toughness >= character->state.max_health * stagger_part || blow.is_critical)) stagger(*character, "hit_front");
}

void Characters::stagger(Character& character, const std::string& name)
{
	const std::string animation = find_variant(character, name);
	const float seconds = get_animation_time(character, animation);
	if (seconds <= 0.0f) return;
	character.stagger_end_tick = get_tick_in(double(seconds));
	character.next_stagger_tick = get_tick_in(double(seconds) + stagger_pause);
	character.state.animation = animation;
	character.state.animation_tick = tick_count;
}

void Characters::add_condition(CharacterId attacker, CharacterId victim, const Condition& condition)
{
	Character* const character = find(victim);
	if (!character || character->state.is_dead || !character->can_be_hurt || random.next_float() * 100.0f >= condition.chance) return;
	std::erase_if(character->conditions, [&](const Character::ActiveCondition& other) { return other.condition.kind == condition.kind; });
	character->conditions.push_back({.condition = condition, .from = attacker, .end_tick = get_tick_in(double(condition.seconds))});
	if (!condition.look.empty()) effects.push_back({.name = condition.look + "_Impact", .position = character->state.position, .yaw = character->state.yaw, .carrier = victim});
	// whatever it was about to do
	if (condition.kind == Condition::Kind::Stunned || condition.kind == Condition::Kind::Afraid)
	{
		character->action.reset();
		character->state.animation.clear();
	}
	if (character->mood != Mood::Fighting && !character->is_held) begin_fight(*character, attacker);
}

bool Characters::has_condition(std::size_t character, Condition::Kind kind) const
{
	return std::ranges::any_of(characters.at(character).conditions, [&](const Character::ActiveCondition& active) { return active.condition.kind == kind; });
}

std::vector<std::string> Characters::get_looks(std::size_t character) const
{
	std::vector<std::string> looks;
	if (characters.at(character).charm_end_tick > 0) looks.emplace_back("Charm");
	for (const Character::ActiveCondition& active : characters.at(character).conditions)
	{
		if (!active.condition.look.empty()) looks.push_back(active.condition.look);
	}
	return looks;
}

void Characters::tick_conditions(Character& character)
{
	const CharacterId own = to_id(std::size_t(&character - characters.data()));
	CharacterId killer = no_character;
	if (character.charm_end_tick > 0 && tick_count >= character.charm_end_tick)
	{
		character.charm_end_tick = 0;
		if (character.mood == Mood::Fighting) end_fight(character);
		effects.push_back({.name = "Charm_Ending", .position = character.state.position, .yaw = character.state.yaw, .carrier = own});
	}
	for (const Character::ActiveCondition& active : character.conditions)
	{
		if (active.condition.kind != Condition::Kind::Burning || !character.can_be_hurt) continue;
		character.state.health = std::max(character.state.health - active.condition.value * seconds_per_tick / character.strength, character.can_die ? 0.0f : 1.0f);
		if (character.state.health <= 0.0f) killer = active.from;
	}
	std::erase_if(character.conditions, [&](const Character::ActiveCondition& active)
	{
		if (tick_count < active.end_tick) return false;
		if (!active.condition.look.empty()) effects.push_back({.name = active.condition.look + "_Ending", .position = character.state.position, .yaw = character.state.yaw, .carrier = own});
		return true;
	});
	if (character.state.health <= 0.0f && !character.state.is_dead) kill(std::size_t(own - first_character_id), killer);
}

bool Characters::suffer(Character& character)
{
	constexpr float flight_distance = 12.0f;
	constexpr double flight_seconds = 3.0;
	const auto find_condition = [&](Condition::Kind kind) { return std::ranges::find_if(character.conditions, [&](const Character::ActiveCondition& active) { return active.condition.kind == kind; }); };
	if (find_condition(Condition::Kind::Stunned) != character.conditions.end())
	{
		character.action.reset();
		if (const std::string animation = find_variant(character, "stunned"); character.state.animation != animation)
		{
			character.state.animation = animation;
			character.state.animation_tick = tick_count;
		}
		return true;
	}
	const auto fear = find_condition(Condition::Kind::Afraid);
	if (fear == character.conditions.end())
	{
		// the end of having been stunned
		if (!character.action && !character.state.animation.empty() && character.state.animation == find_variant(character, "stunned")) character.state.animation.clear();
		return false;
	}
	if (!character.action || tick_count >= character.action->end_tick)
	{
		const glm::vec3 from = find_position(fear->from).value_or(character.state.position);
		const glm::vec2 way = glm::vec2(character.state.position - from);
		// not all of them into the same direction
		const float angle = (random.next_float() - 0.5f) * 1.5f + (glm::length(way) > 0.01f ? std::atan2(way.x, way.y) : character.state.yaw);
		const glm::vec3 wish = character.state.position + glm::vec3(std::sin(angle), std::cos(angle), 0.0f) * flight_distance;
		character.action = make_walk({navigation.find_ground(wish, flight_distance * 0.5f).value_or(character.state.position)}, close_enough, flight_seconds, true);
		character.state.animation.clear();
	}
	if (act(character, *character.action)) character.action.reset();
	return true;
}

void Characters::add_zone(CharacterId owner, float radius, float seconds, const Condition& condition)
{
	if (const std::optional<glm::vec3> position = find_position(owner)) zones.push_back({.position = *position, .radius = radius, .owner = owner, .condition = condition, .end_tick = get_tick_in(double(seconds)), .number = next_number++});
}

void Characters::tick_zones()
{
	constexpr uint64_t interval = 30;
	std::erase_if(zones, [&](const Zone& zone) { return tick_count >= zone.end_tick; });
	if (tick_count % interval != 0) return;
	for (const Zone& zone : zones)
	{
		for (std::size_t i = 0; i < characters.size(); i++)
		{
			const CharacterId id = to_id(i);
			if (glm::distance(characters[i].state.position, zone.position) < zone.radius + characters[i].source.radius && can_be_target(id) && are_enemies(zone.owner, id)) add_condition(zone.owner, id, zone.condition);
		}
	}
}

std::vector<CharacterId> Characters::find_enemies(CharacterId of, float max_distance) const
{
	std::vector<std::pair<float, CharacterId>> found;
	const std::optional<glm::vec3> position = find_position(of);
	if (!position) return {};
	for (std::size_t i = 0; i < characters.size(); i++)
	{
		const CharacterId id = to_id(i);
		const float distance = glm::distance(characters[i].state.position, *position);
		if (distance <= max_distance && can_be_target(id) && are_enemies(of, id)) found.emplace_back(distance, id);
	}
	std::ranges::sort(found);
	std::vector<CharacterId> enemies;
	for (const auto& [distance, id] : found) enemies.push_back(id);
	return enemies;
}

std::optional<glm::vec3> Characters::find_middle(CharacterId id) const
{
	const std::optional<glm::vec3> position = find_position(id);
	return position ? std::optional(*position + glm::vec3(0.0f, 0.0f, get_height(id) * 0.6f)) : std::nullopt;
}

void Characters::reel(Character& character)
{
	move_forwards(character, character.animation_times->at(character.state.animation).get_speed(float(tick_count - character.state.animation_tick) * seconds_per_tick) * seconds_per_tick);
	if (tick_count + 1 < character.stagger_end_tick) return;
	// what it was about to do is over
	character.state.animation.clear();
	character.action.reset();
}

void Characters::kill(std::size_t index, CharacterId attacker)
{
	Character& character = characters.at(index);
	if (character.state.is_dead) return;
	character.state.is_dead = true;
	character.state.is_fighting = false;
	character.state.health = 0.0f;
	character.state.speed = 0.0f;
	character.mood = Mood::Calm;
	character.enemy = no_character;
	character.action.reset();
	character.order.reset();
	character.conditions.clear();
	constexpr uint32_t count = 5;
	const uint32_t choice = random.next();
	character.state.animation.clear();
	for (uint32_t i = 0; i < count && character.state.animation.empty(); i++) character.state.animation = find_variant(character, std::format("die_melee_0{}", (choice + i) % count + 1));
	// some have only one
	if (character.state.animation.empty()) character.state.animation = find_variant(character, "die_01");
	character.state.animation_tick = tick_count;
	reports.push_back({.kind = Report::Kind::Death, .character = index, .victim = to_id(index), .attacker = attacker});
}

std::size_t Characters::strike(CharacterId attacker, float strike_reach, const Impact& impact, bool is_all_around)
{
	const std::optional<glm::vec3> position = find_position(attacker);
	if (!position) return 0;
	const float yaw = find_yaw(attacker);
	std::size_t hits = 0;
	for (std::size_t i = 0; i < characters.size(); i++)
	{
		const CharacterId id = to_id(i);
		const glm::vec3 way = characters[i].state.position - *position;
		const float distance = glm::length(glm::vec2(way));
		if (distance > strike_reach + get_radius(attacker) + characters[i].source.radius || std::abs(way.z) > max_blow_height || !can_be_target(id) || !are_enemies(attacker, id)) continue;
		if (!is_all_around && distance > 0.3f && std::abs(get_turn(yaw, get_yaw(way))) > max_blow_angle) continue;
		hit(attacker, id, impact);
		hits++;
	}
	smash(attacker, [&](const Breakable& breakable)
	{
		const glm::vec3 way = breakable.middle - *position;
		const float distance = glm::length(glm::vec2(way));
		if (distance > strike_reach + get_radius(attacker) + breakable.radius || std::abs(way.z) > max_blow_height) return false;
		return is_all_around || distance < 0.3f || std::abs(get_turn(yaw, get_yaw(way))) <= max_blow_angle;
	});
	return hits;
}

bool Characters::smash(CharacterId attacker, const std::function<bool(const Breakable&)>& is_hit)
{
	if (attacker >= first_character_id && !serves_players(attacker)) return false;
	return std::erase_if(breakables, [&](const Breakable& breakable)
	{
		if (!is_hit(breakable)) return false;
		reports.push_back({.kind = Report::Kind::Break, .text = breakable.name, .attacker = attacker});
		return true;
	}) > 0;
}

CharacterId Characters::find_focus(CharacterId attacker, glm::vec3 direction) const
{
	constexpr float angle = 0.4f;
	constexpr float distance = 45.0f;
	constexpr float dragon_distance = 250.0f;
	return find_aimed_enemy(attacker, direction, angle, is_dragon(attacker) ? dragon_distance : distance);
}

bool Characters::is_at_rest(std::size_t index) const
{
	constexpr double pause = 0.4;
	const Character& character = characters.at(index);
	return character.state.is_dead && tick_count >= character.state.animation_tick + uint64_t((double(get_animation_time(character, character.state.animation)) + pause) * double(ticks_per_second));
}

CharacterId Characters::find_aimed_enemy(CharacterId attacker, glm::vec3 direction, float max_angle, float max_distance) const
{
	const std::optional<glm::vec3> position = find_position(attacker);
	const float length = glm::length(direction);
	if (!position || !(length > 0.01f)) return no_character;
	const glm::vec3 start = *position + glm::vec3(0.0f, 0.0f, get_height(attacker) * shoulder_part);
	CharacterId best = no_character;
	float best_angle = max_angle;
	for (std::size_t i = 0; i < characters.size(); i++)
	{
		const CharacterId id = to_id(i);
		if (!can_be_target(id) || !are_enemies(attacker, id)) continue;
		const glm::vec3 way = *find_middle(id) - start;
		const float distance = glm::length(way);
		if (distance > max_distance || distance < 0.01f) continue;
		const float angle = std::acos(std::clamp(glm::dot(way / distance, direction / length), -1.0f, 1.0f));
		if (angle >= best_angle || collision.cast_ray(start, way / distance, distance)) continue;
		best_angle = angle;
		best = id;
	}
	return best;
}

std::optional<glm::vec3> Characters::find_aim(CharacterId attacker, glm::vec3 direction, float max_angle, float max_distance) const
{
	const CharacterId enemy = find_aimed_enemy(attacker, direction, max_angle, max_distance);
	if (enemy == no_character) return std::nullopt;
	return *find_middle(enemy) - *find_position(attacker) - glm::vec3(0.0f, 0.0f, get_height(attacker) * shoulder_part);
}

void Characters::shoot(CharacterId attacker, glm::vec3 direction, const Impact& impact, float explosion_radius, CharacterId target)
{
	if (const std::optional<glm::vec3> position = find_position(attacker)) launch({.position = *position + glm::vec3(0.0f, 0.0f, get_height(attacker) * shoulder_part), .owner = attacker, .impact = impact, .explosion_radius = explosion_radius, .target = target}, direction);
}

void Characters::shoot_at(CharacterId attacker, CharacterId target, glm::vec3 direction, const Impact& impact, float explosion_radius)
{
	const std::optional<glm::vec3> position = find_position(attacker);
	const std::optional<glm::vec3> goal = target == no_character ? std::nullopt : find_middle(target);
	if (position && goal) direction = *goal - *position - glm::vec3(0.0f, 0.0f, get_height(attacker) * shoulder_part);
	shoot(attacker, direction, impact, explosion_radius, target);
}

void Characters::shoot_from(CharacterId attacker, glm::vec3 start, glm::vec3 direction, float speed, const Impact& impact, float explosion_radius, CharacterId target)
{
	const std::size_t count = projectiles.size();
	launch({.position = start, .owner = attacker, .impact = impact, .explosion_radius = explosion_radius, .target = target}, direction);
	if (projectiles.size() > count) projectiles.back().velocity = glm::normalize(projectiles.back().velocity) * speed;
}

void Characters::shoot_trap(glm::vec3 start, glm::vec3 direction, float speed, float damage, const std::string& flight_look, const std::string& end_look)
{
	const std::size_t count = projectiles.size();
	launch({.position = start, .impact = {.kind = rpg::DamageKind::Magic, .strength = 0.0f, .extra_damage = damage, .flight_look = flight_look, .end_look = end_look}, .is_trap = true}, direction);
	if (projectiles.size() > count && speed > 0.0f) projectiles.back().velocity = glm::normalize(projectiles.back().velocity) * speed;
}

void Characters::launch(Projectile projectile, glm::vec3 direction)
{
	const float length = glm::length(direction);
	if (!(length > 0.01f) || !std::isfinite(length)) return;
	projectile.velocity = direction / length * (projectile.impact.kind == rpg::DamageKind::Magic ? spell_speed : arrow_speed);
	projectile.end_tick = get_tick_in(projectile_seconds);
	projectile.number = next_number++;
	projectiles.push_back(std::move(projectile));
}

void Characters::tick_projectiles()
{
	std::erase_if(projectiles, [&](Projectile& projectile)
	{
		if (tick_count >= projectile.end_tick) return true;
		if (const std::optional<glm::vec3> goal = projectile.target != no_character && is_alive(projectile.target) ? find_middle(projectile.target) : std::nullopt)
		{
			// a curve instead of a corner
			constexpr float turn_part = 10.0f * seconds_per_tick;
			const float speed = glm::length(projectile.velocity);
			const glm::vec3 way = *goal - projectile.position;
			const glm::vec3 direction = projectile.velocity / speed + (glm::length(way) > 0.1f ? glm::normalize(way) : glm::vec3(0.0f)) * turn_part;
			if (glm::length(direction) > 0.01f) projectile.velocity = glm::normalize(direction) * speed;
		}
		const glm::vec3 step = projectile.velocity * seconds_per_tick;
		const float length = glm::length(step);
		const std::optional<float> wall = collision.cast_ray(projectile.position, step / length, length);
		const glm::vec3 end = projectile.position + (wall ? step / length * *wall : step);
		const auto is_hit = [&](CharacterId id)
		{
			if (!can_be_target(id) || evades(id) || (projectile.is_trap ? id >= first_character_id : !are_enemies(projectile.owner, id))) return false;
			const float radius = get_radius(id);
			glm::vec3 middle = *find_position(id);
			middle.z = std::clamp((projectile.position.z + end.z) / 2.0f, middle.z + std::min(radius, get_height(id) / 2.0f), middle.z + std::max(get_height(id) - radius, get_height(id) / 2.0f));
			return get_distance_to_line(middle, projectile.position, end) < radius + projectile_radius;
		};
		CharacterId victim = no_character;
		for (std::size_t i = 0; i < players.size() && victim == no_character; i++) victim = is_hit(CharacterId(i)) ? CharacterId(i) : no_character;
		for (std::size_t i = 0; i < characters.size() && victim == no_character; i++) victim = is_hit(to_id(i)) ? to_id(i) : no_character;
		if (victim != no_character && projectile.is_trap) reports.push_back({.kind = Report::Kind::Blow, .victim = victim, .attacker = no_character, .blow = {.damage = projectile.impact.extra_damage}});
		else if (victim != no_character) hit(projectile.owner, victim, projectile.impact);
		projectile.position = end;
		if (projectile.explosion_radius > 0.0f && (victim != no_character || wall))
		{
			for (std::size_t i = 0; i < characters.size(); i++)
			{
				const CharacterId id = to_id(i);
				if (id != victim && glm::distance(*find_middle(id), end) - get_radius(id) < projectile.explosion_radius && can_be_target(id) && are_enemies(projectile.owner, id)) hit(projectile.owner, id, projectile.impact);
			}
		}
		const bool has_smashed = victim == no_character && !projectile.is_trap && smash(projectile.owner, [&](const Breakable& breakable) { return get_distance_to_line(breakable.middle, projectile.position - step, end) < breakable.radius + projectile_radius; });
		const bool is_over = victim != no_character || wall.has_value() || has_smashed;
		if (is_over && projectile.explosion_radius > 0.0f) smash(projectile.owner, [&](const Breakable& breakable) { return glm::distance(breakable.middle, end) < projectile.explosion_radius + breakable.radius; });
		if (is_over && !projectile.impact.end_look.empty()) effects.push_back({.name = projectile.impact.end_look, .position = end, .yaw = std::atan2(projectile.velocity.x, projectile.velocity.y)});
		return is_over;
	});
}

void Characters::add_fight_functions()
{
	const auto add = [this](const char* name, ScriptHost::Function function) { scripts.set_function(name, std::move(function)); };
	const auto get_end = [this](double seconds) { return std::max(get_tick_in(seconds), tick_count + 1); };
	add("GiveEnemy", [this](Arguments)
	{
		const Character& own = get_current();
		return give(double(own.mood == Mood::Fighting && is_alive(own.enemy) ? own.enemy : no_character));
	});
	add("GiveHitpointsPercentage", [this](Arguments arguments)
	{
		const Character* const character = find(arguments.empty() ? current : get_id(arguments, 0));
		return give(character ? double(character->state.health / character->state.max_health) * 100.0 : 100.0);
	});
	add("IsMeleeAttackPossible", [this](Arguments)
	{
		const Character& own = get_current();
		return give((own.source.combat.strikes_standing || own.source.combat.strikes_running) && (!own.animation_times || !find_attack(own, Attack::Kind::Melee, false, 0).empty()));
	});
	add("IsRangedAttackPossible", [this](Arguments) { return give(!find_attack(get_current(), Attack::Kind::Shot, false, 0).empty()); });
	add("MeleeAttack", [this, get_end](Arguments arguments)
	{
		const bool runs_in = get_number(arguments, 2, 0.0) != 0.0 && get_current().source.combat.strikes_running;
		return begin({.task = Attack{.target = get_id(arguments, 0), .kind = Attack::Kind::Melee, .runs_in = runs_in}, .end_tick = get_end(get_number(arguments, 1))});
	});
	add("RangedAttack", [this, get_end](Arguments arguments) { return begin({.task = Attack{.target = get_id(arguments, 0), .kind = Attack::Kind::Shot}, .end_tick = get_end(get_number(arguments, 1))}); });
	add("GetLineOfSight", [this, get_end](Arguments arguments) { return begin({.task = SeekSight{.target = get_id(arguments, 0)}, .end_tick = get_end(get_number(arguments, 1))}); });
	add("UseSkill", [this, get_end](Arguments arguments)
	{
		constexpr double max_seconds = 4.0;
		constexpr std::array<std::pair<std::string_view, float>, 9> spells{{{"magic missile", 1.0f}, {"fireball", 1.5f}, {"magic blast", 1.4f}, {"firewall", 1.2f}, {"poison arrows", 1.1f}, {"stun arrows", 1.0f}, {"explosive arrows", 1.4f}, {"splitting arrows", 1.2f}, {"creature_magicmissile", 1.0f}}};
		const std::string name = formats::to_lower(get_text(arguments, 0));
		Attack attack{.target = get_id(arguments, 2), .kind = Attack::Kind::Gesture};
		const auto spell = std::ranges::find(spells, std::string_view(name), &std::pair<std::string_view, float>::first);
		// its own values count more
		const std::vector<std::pair<std::string, world::SkillPower>>& powers = get_current().source.skill_powers;
		const auto power = std::ranges::find(powers, name, &std::pair<std::string, world::SkillPower>::first);
		if (power != powers.end())
		{
			attack.power = power->second;
			attack.kind = power->second.is_blow ? Attack::Kind::Melee : Attack::Kind::Spell;
			attack.runs_in = power->second.is_blow;
			attack.spell = name;
			attack.strength = power->second.strength;
			return begin({.task = std::move(attack), .end_tick = get_end(max_seconds)});
		}
		if (spell != spells.end()) attack.kind = Attack::Kind::Spell;
		attack.spell = name;
		if (spell != spells.end()) attack.strength = spell->second;
		else if (name == "healing") attack.kind = Attack::Kind::Healing;
		return begin({.task = std::move(attack), .end_tick = get_end(max_seconds)});
	});
	add("RepelHandled", [this](Arguments)
	{
		Character& own = get_current();
		if (own.mood == Mood::Returning)
		{
			own.mood = Mood::Calm;
			own.state.health = own.state.max_health;
			own.needs_new_run = true;
		}
		return begin({.task = Wait(), .end_tick = tick_count + 1});
	});
}
} // namespace sim
