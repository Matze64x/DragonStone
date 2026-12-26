// groups of enemies that only appear when a player comes near
#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>

#include "formats/text.hpp"
#include "game/game.hpp"

namespace game
{
namespace
{
constexpr std::string_view name_start = "encounter/";
// nobody sees them appear, as they are only drawn from closer by
constexpr float appearance_distance = 80.0f;
constexpr float forget_seconds = 600.0f;

// Where somebody of a group stands. The number is that within the group, which is turned by its name.
float get_angle(int number, const std::string& group)
{
	constexpr float golden_angle = 2.4f;
	return float(number) * golden_angle + float(std::hash<std::string>()(group) % 628) / 100.0f;
}
} // namespace

glm::vec3 Game::find_place_around(glm::vec3 middle, float radius, int number, const std::string& group) const
{
	constexpr float distance = 1.8f;
	if (!collision) return middle;
	const float angle = get_angle(number, group);
	const glm::vec3 direction(std::sin(angle), std::cos(angle), 0.0f);
	const float wanted = distance * std::sqrt(float(number));
	const glm::vec3 start = middle + glm::vec3(0.0f, 0.0f, 1.0f);
	const float free = collision->cast_ray(start, direction, wanted + radius).value_or(wanted + radius);
	const glm::vec3 place = start + direction * std::max(free - radius, 0.0f);
	// nobody has to stand over an abyss
	return collision->cast_ray(place, glm::vec3(0.0f, 0.0f, -1.0f), 2.5f) ? place - glm::vec3(0.0f, 0.0f, 0.8f) : middle;
}

std::vector<std::string> Game::list_encounter_enemies(const std::string& point) const
{
	std::vector<std::string> names;
	const auto record = encounters.find(point);
	const auto source = triggers.encounter_points.find(point);
	const auto zone = source == triggers.encounter_points.end() ? encounter_zones.end() : encounter_zones.find(source->second.zone);
	if (record == encounters.end() || !record->second.choice || zone == encounter_zones.end() || std::size_t(*record->second.choice) >= zone->second.size()) return names;
	int count = 0;
	for (const world::EncounterMember& member : zone->second[std::size_t(*record->second.choice)].members) count += member.count;
	for (int i = 0; i < count; i++) names.push_back(std::format("{}{}/{}/{}", name_start, point, record->second.round, i));
	return names;
}

std::optional<world::Character> Game::make_encounter_enemy(const std::string& name) const
{
	if (!name.starts_with(name_start)) return std::nullopt;
	const std::size_t last = name.rfind('/');
	const std::size_t round = name.rfind('/', last - 1);
	if (round < name_start.size()) return std::nullopt;
	const auto source = triggers.encounter_points.find(name.substr(name_start.size(), round - name_start.size()));
	int number = -1;
	std::from_chars(name.data() + last + 1, name.data() + name.size(), number);
	if (source == triggers.encounter_points.end() || number < 0) return std::nullopt;
	const auto record = encounters.find(source->first);
	const auto zone = encounter_zones.find(source->second.zone);
	if (record == encounters.end() || !record->second.choice || zone == encounter_zones.end() || std::size_t(*record->second.choice) >= zone->second.size()) return std::nullopt;
	int first = 0;
	for (const world::EncounterMember& member : zone->second[std::size_t(*record->second.choice)].members)
	{
		if (number >= first + member.count)
		{
			first += member.count;
			continue;
		}
		const auto prototype = character_prototypes.find(member.prototype);
		if (prototype == character_prototypes.end()) return std::nullopt;
		world::Character character = world::make_encounter_character(prototype->second, member);
		character.name = name;
		character.level_directory = source->second.level_directory;
		// they stand around the point
		const float angle = get_angle(number, source->first);
		character.position = source->second.position;
		character.direction = glm::vec3(std::sin(angle), std::cos(angle), 0.0f);
		if (number > 0) character.position = find_place_around(character.position, character.radius, number, source->first);
		return character;
	}
	return std::nullopt;
}

void Game::begin_encounter(const std::string& point)
{
	const auto source = triggers.encounter_points.find(point);
	const auto zone = source == triggers.encounter_points.end() ? encounter_zones.end() : encounter_zones.find(source->second.zone);
	if (!awake_encounters.insert(point).second || zone == encounter_zones.end() || zone->second.empty()) return;
	EncounterRecord& record = encounters[point];
	if (!record.choice)
	{
		float sum = 0.0f;
		for (const world::Encounter& encounter : zone->second) sum += encounter.frequency;
		float rest = random.next_float() * sum;
		int32_t choice = 0;
		while (std::size_t(choice) + 1 < zone->second.size() && rest >= zone->second[std::size_t(choice)].frequency) rest -= zone->second[std::size_t(choice++)].frequency;
		record.choice = choice;
		record.tick = tick_count;
	}
	sim::Characters& characters = *simulation->get_characters();
	for (const std::string& name : list_encounter_enemies(point))
	{
		// those that the players have killed stay dead
		const auto known = character_records.find(name);
		if (characters.find_index(name) || (known != character_records.end() && known->second.is_dead)) continue;
		std::optional<world::Character> enemy = make_encounter_enemy(name);
		if (!enemy) continue;
		equip(*enemy);
		characters.add(std::move(*enemy));
	}
	add_copies();
	fit_levels();
}

void Game::tick_encounters()
{
	constexpr uint64_t interval = 30;
	if (tick_count % interval != 0) return;
	for (const auto& [name, point] : triggers.encounter_points)
	{
		if (awake_encounters.contains(name) || !is_here(point.level_directory)) continue;
		bool is_near = false;
		// dragons only meet what flies and shoots
		for (std::size_t i = 0; i < simulation->get_player_count(); i++) is_near = is_near || (!simulation->get_player(i).is_dragon && glm::distance(simulation->get_player(i).position, point.position) < appearance_distance);
		if (!is_near) continue;
		if (const auto record = encounters.find(name); record != encounters.end())
		{
			if (record->second.is_prevented) continue;
			// some are followed by others when the players come back much later
			const std::vector<std::string> enemies = list_encounter_enemies(name);
			const auto is_dead_enemy = [&](const std::string& enemy) { const auto known = character_records.find(enemy); return known != character_records.end() && known->second.is_dead; };
			const auto zone = encounter_zones.find(point.zone);
			const bool can_return = !enemies.empty() && zone->second[std::size_t(*record->second.choice)].members.front().returns;
			if (can_return && std::ranges::all_of(enemies, is_dead_enemy) && float(tick_count - std::min(record->second.tick, tick_count)) * sim::seconds_per_tick > forget_seconds) repeat_encounter(name);
		}
		begin_encounter(name);
	}
}

void Game::repeat_encounter(const std::string& point)
{
	EncounterRecord& record = encounters[point];
	for (const std::string& name : list_encounter_enemies(point))
	{
		character_records.erase(name);
		std::erase_if(character_records, [&](const auto& entry) { return is_copy(entry.first) && get_first_name(entry.first) == name; });
	}
	record.choice.reset();
	record.round++;
	awake_encounters.erase(point);
}

std::size_t Game::begin_all_encounters()
{
	std::size_t count = 0;
	for (const auto& [name, point] : triggers.encounter_points)
	{
		if (!simulation || !is_here(point.level_directory)) continue;
		begin_encounter(name);
		for (const std::string& enemy : list_encounter_enemies(name)) count += simulation->get_characters()->find_index(enemy).has_value();
	}
	return count;
}
} // namespace game
