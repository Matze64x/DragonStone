// how a game is saved and continued
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

#include "formats/error.hpp"
#include "formats/text.hpp"
#include "game/game.hpp"
#include "game/visitors.hpp"

namespace game
{
bool Game::is_intro(world::Episode episode, const std::string& level_directory)
{
	// in Flames of Vengeance, the class is chosen before the game begins
	return episode == world::Episode::EgoDraconis && formats::to_lower(level_directory).starts_with("world/004_tutorial/");
}

bool Game::can_share(uint32_t ignored_players) const
{
	return simulation && !level_request && videos.empty() && !creation && !dialog && !message && !cutscene && !camera_shot && is_everybody_calm(ignored_players) && transformations.empty();
}

bool Game::is_everybody_calm(uint32_t ignored_players) const
{
	for (std::size_t i = 0; i < heroes.size(); i++)
	{
		if ((ignored_players >> i & 1u) != 0) continue;
		if (is_busy(i) || is_dead(i) || simulation->is_fighting(i) || !simulation->get_player(i).is_on_ground) return false;
	}
	return true;
}

uint64_t Game::get_checksum() const
{
	// FNV-1a
	uint64_t checksum = 14695981039346656037ull;
	const auto add = [&](const auto& value)
	{
		for (const std::byte byte : std::as_bytes(std::span(&value, 1))) checksum = (checksum ^ uint64_t(byte)) * 1099511628211ull;
	};
	const auto add_place = [&](glm::vec3 position, float yaw)
	{
		for (const float number : {position.x, position.y, position.z, yaw}) add(number);
	};
	add(tick_count);
	add(random.get_state());
	add(uint64_t(global_events.size()));
	add(uint64_t(quest_log.size()));
	add(uint64_t(timers.size()));
	add(uint64_t(dropped_bags.size()));
	for (const rpg::Hero& hero : heroes)
	{
		add(hero.health);
		add(hero.mana);
		add(hero.gold);
		add(hero.experience);
		add(uint64_t(hero.inventory.get_bag().size()));
	}
	if (!simulation) return checksum;
	for (std::size_t i = 0; i < simulation->get_player_count(); i++) add_place(simulation->get_player(i).position, simulation->get_player(i).yaw);
	const sim::Characters& characters = *simulation->get_characters();
	for (std::size_t i = 0; i < characters.get_count(); i++)
	{
		const sim::CharacterState& state = characters.get_state(i);
		add_place(state.position, state.yaw);
		add(state.health);
	}
	return checksum;
}

bool Game::take_autosave_request()
{
	return can_save() && std::exchange(wants_autosave, false);
}

SaveData Game::save()
{
	const sim::PlayerState& player = own_state();
	SaveData data{.episode = setup.episode, .place = {.level_directory = level_name, .position = player.position, .yaw = player.yaw}, .story = story_machine->get_state(), .character_records = character_records, .item_records = item_records, .hidden_scenery = hidden_scenery, .global_events = global_events, .dialog_flags = dialog_flags, .faction_attitudes = faction_changes, .timers = timers, .later_events = later_events, .registrations = registrations, .quest_log = quest_log, .known_markers = known_markers, .lasting_effects = lasting_effects, .closed_shrines = closed_shrines, .summons = summons, .can_be_dragon = can_be_dragon, .disabled_dragon_zones = disabled_dragon_zones, .known_formulas = known_formulas, .has_creature = has_creature, .item_moves = item_moves, .item_links = item_links, .passengers = passengers, .choosy_areas = choosy_areas, .lighting = lighting, .encounters = encounters, .lamps = lamps, .can_use_dragon_stone = can_use_dragon_stone, .dragon_stone_return = dragon_stone_return, .countdown = countdown, .crews = crews, .watchers = watchers, .escorts = escorts, .shown_paths = shown_paths, .staging = staging, .dropped_bags = dropped_bags, .heroes = {heroes.front()}, .characters = {}, .created_count = created_count, .random = random.get_state(), .tick_count = tick_count};
	// the story goes on without the others, but not without what they carry of it
	for (std::size_t i = 1; i < heroes.size(); i++)
	{
		rpg::Hero other = heroes[i];
		hand_over(other, data.heroes.front());
	}
	const sim::Characters& characters = *simulation->get_characters();
	for (std::size_t i = 0; i < characters.get_count(); i++)
	{
		const world::Character& source = characters.get_source(i);
		// those that are elsewhere come back by their records
		if (!characters.get_state(i).is_on_stage) continue;
		// it is made again
		if (source.name == creature_name) continue;
		const std::string name = formats::to_lower(source.name);
		data.characters.push_back({.name = name, .prototype = created_characters.contains(name) ? formats::to_lower(source.prototype) : std::string(), .memory = characters.remember(i)});
	}
	// those that came later are in another order after loading
	std::ranges::sort(data.characters, {}, &SaveData::Present::name);

	return data;
}

void Game::load(SaveData data)
{
	if (data.episode != setup.episode || data.story.goals.size() != story_machine->get_state().goals.size()) throw formats::FormatError("The saved game belongs to another story");
	// whatever goes on now has never happened
	dialog.reset();
	remarks.clear();
	next_dialogs.clear();
	held_characters.clear();
	message.reset();
	videos.clear();
	creation.reset();
	next_messages.clear();
	camera_shot.reset();
	camera_shot_text.clear();
	hint.clear();
	hint_name.clear();
	cutscene = wants_autosave = false;
	simulation.reset();
	navigation.reset();
	collision.reset();

	story_machine->restore(std::move(data.story));
	character_records = std::move(data.character_records);
	item_records = std::move(data.item_records);
	// older versions forgot what the dead had
	for (const auto& [name, record] : character_records)
	{
		if (record.is_dead) leave_belongings(name);
	}
	hidden_scenery = std::move(data.hidden_scenery);
	global_events = std::move(data.global_events);
	dialog_flags = std::move(data.dialog_flags);
	factions = original_factions;
	faction_changes = std::move(data.faction_attitudes);
	for (const auto& [groups, attitude] : faction_changes) factions.set_attitude(groups.first, groups.second, attitude);
	timers = std::move(data.timers);
	later_events = std::move(data.later_events);
	registrations = std::move(data.registrations);
	quest_log = std::move(data.quest_log);
	if (data.known_markers) known_markers = std::move(*data.known_markers);
	else reset_markers();
	lasting_effects = std::move(data.lasting_effects);
	effects.clear();
	closed_shrines = std::move(data.closed_shrines);
	summons = std::move(data.summons);
	transformations.clear();
	can_be_dragon = data.can_be_dragon;
	disabled_dragon_zones = std::move(data.disabled_dragon_zones);
	known_formulas = std::move(data.known_formulas);
	has_creature = data.has_creature;
	fade = {};
	item_moves = std::move(data.item_moves);
	item_links = std::move(data.item_links);
	passengers = std::move(data.passengers);
	choosy_areas = std::move(data.choosy_areas);
	lighting = std::move(data.lighting);
	encounters = std::move(data.encounters);
	lamps = std::move(data.lamps);
	lamp_version++;
	can_use_dragon_stone = data.can_use_dragon_stone;
	dragon_stone_return = std::move(data.dragon_stone_return);
	countdown = std::move(data.countdown);
	crews = std::move(data.crews);
	watchers = std::move(data.watchers);
	escorts = std::move(data.escorts);
	shown_paths = std::move(data.shown_paths);
	staging = std::move(data.staging);
	dropped_bags = std::move(data.dropped_bags);
	entered_traps.clear();
	has_ended = false;
	has_loaded = true;
	awake_encounters.clear();
	burns.clear();
	stuns.clear();
	// only the hero of the first player is in there; the others stay as they are, but for what belongs to the story
	if (data.heroes.empty()) throw formats::FormatError("The saved game has no hero");
	heroes.front() = std::move(data.heroes.front());
	for (std::size_t i = 1; i < heroes.size(); i++)
	{
		settle_items(heroes.front(), heroes[i]);
		if (is_dead(i)) heroes[i].health = float(rpg::get_max_health(heroes[i]));
	}
	acting = talker = last_chooser = 0;
	// whoever shows them has to look again
	const uint64_t version = sessions.front().outfit_version + 1;
	sessions.assign(heroes.size(), {});
	for (Session& session : sessions) session.outfit_version = version;
	created_count = data.created_count;
	created_characters.clear();
	random.set_state(data.random);
	tick_count = cutscene_tick = data.tick_count;
	visibility_version++;
	// the story already knows that the players are there
	level_name = data.place.level_directory;
	level_request = std::move(data.place);
	departure.reset();
	returning_characters = std::move(data.characters);
	returns = true;
}

Snapshot Game::take_snapshot(std::span<const uint32_t> players)
{
	Snapshot snapshot{.save = save(), .seed = setup.seed, .seats = {}};
	for (std::size_t i = 0; i < heroes.size() && i < players.size(); i++)
	{
		const sim::PlayerState& state = simulation->get_player(i);
		snapshot.seats.push_back({.player = players[i], .hero = heroes[i], .place = std::pair(state.position, state.yaw)});
	}
	return snapshot;
}

void Game::load(Snapshot snapshot)
{
	if (snapshot.seats.empty()) throw formats::FormatError("Nobody plays in this game");
	load(std::move(snapshot.save));
	setup.seed = snapshot.seed;
	heroes.clear();
	returning_places.clear();
	for (Snapshot::Seat& seat : snapshot.seats)
	{
		// whoever has fallen before gets another chance
		if (seat.hero.health <= 0.0f) seat.hero.health = float(rpg::get_max_health(seat.hero));
		heroes.push_back(std::move(seat.hero));
		returning_places.push_back(seat.place);
	}
	const uint64_t version = sessions.front().outfit_version;
	sessions.assign(heroes.size(), {});
	for (Session& session : sessions) session.outfit_version = version;
	burns.assign(heroes.size(), {});
	stuns.assign(heroes.size(), {});
}

void Game::bring_back_characters()
{
	sim::Characters& characters = *simulation->get_characters();
	for (const SaveData::Present& present : std::exchange(returning_characters, {}))
	{
		std::optional<std::size_t> character = characters.find_index(present.name);
		// somebody has left in the meantime
		if (is_copy(present.name) && !is_copy_needed(present.name)) continue;
		if (!character)
		{
			const auto prototype = character_prototypes.find(present.prototype);
			const auto source = all_characters.find(present.name);
			std::optional<world::Character> enemy = is_copy(present.name) ? make_copy(present.name) : make_encounter_enemy(present.name);
			if (!enemy && prototype == character_prototypes.end() && source == all_characters.end()) continue;
			world::Character added = enemy ? std::move(*enemy) : prototype == character_prototypes.end() ? source->second : prototype->second;
			added.name = present.name;
			added.level_directory = level_name;
			added.position = present.memory.position;
			equip(added);
			character = characters.add(std::move(added));
			if (prototype != character_prototypes.end()) created_characters.insert(present.name);
			update_character(present.name);
		}
		fit_levels();
		characters.set_on_stage(*character, true);
		characters.restore(*character, present.memory);
	}
}
} // namespace game
