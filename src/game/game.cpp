#include "game/game.hpp"
#include "world/buildings.hpp"
#include "world/sounds.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <string_view>
#include <numbers>
#include <cmath>
#include <format>
#include <limits>
#include <stdexcept>
#include <utility>

#include "formats/text.hpp"
#include "formats/xml_document.hpp"
#include "profile/profile.hpp"
#include "sim/geometry.hpp"
#include "world/xml_values.hpp"

namespace game
{
namespace
{
constexpr const char* mind_reading = "mindread";
constexpr const char* player_name = "player";
constexpr const char* engine_object = "ENGINE_Divinity";
constexpr const char* player_object = "CHARACTER_Player";
constexpr float max_interaction_distance = 2.8f;

float to_yaw(glm::vec3 direction)
{
	return std::atan2(direction.x, direction.y);
}

std::string read_script(const formats::GameFiles& files, const formats::GameFiles::Entry& entry)
{
	const std::vector<std::byte> data = files.read(entry);
	return {reinterpret_cast<const char*>(data.data()), data.size()};
}

std::unordered_map<std::string, std::string> load_hints(const formats::GameFiles& files, world::Episode episode)
{
	std::unordered_map<std::string, std::string> hints;
	const std::optional<formats::XmlDocument> document = world::read_xml(files, world::get_episode_directory(episode) + "/story/subtitles.xml");
	if (!document) return hints;
	for (const formats::XmlElement list : document->get_root().get_children())
	{
		for (const formats::XmlElement hint : list.get_children()) hints.try_emplace(formats::to_lower(hint.find_attribute("UUID").value_or("")), std::string(hint.find_attribute("Name").value_or("")));
	}
	return hints;
}
} // namespace

Game::Game(const formats::GameFiles& files, Setup new_setup) : files(files), setup(std::move(new_setup)), all_characters(world::load_all_characters(files, setup.episode)), character_prototypes(world::load_character_prototypes(files, setup.episode)), triggers(world::load_triggers(files, setup.episode)), traps(world::load_traps(files, setup.episode)), paths(world::load_paths(files, setup.episode)), quests(world::load_quests(files, setup.episode)), hints(load_hints(files, setup.episode)), item_data(world::load_item_data(files, setup.episode)), skill_data(world::load_skill_data(files, setup.episode)), dragon_stats(world::load_dragon_stats(files, setup.episode)), map_data(world::load_map_data(files, setup.episode)), effect_data(world::load_effect_data(files)), factions(world::load_factions(files, setup.episode)), original_factions(factions), random(setup.seed)
{
	world::KnownItems known = world::load_known_items(files, setup.episode);
	known_items = std::move(known.kinds);
	map_data.add_entrances(known.entrances);
	encounter_zones = world::load_encounters(files, setup.episode);
	const std::string name = world::get_episode_directory(setup.episode) + "/story/story.div.osi";
	const formats::GameFiles::Entry* const entry = files.find(name);
	if (!entry) throw std::runtime_error(std::format("The game has no file \"{}\"", name));
	story = formats::read_osiris(files.read(*entry));
	story_machine = std::make_unique<story::StoryMachine>(story, static_cast<story::StoryHost&>(*this));
	story_characters = find_story_characters(story);
	add_story_calls();
	for (auto& [character_name, character] : all_characters) equip(character);
	for (auto& [character_name, character] : character_prototypes) equip(character);
	reset_markers();
}

Game::~Game() = default;

void Game::start(std::optional<LevelRequest> first_level)
{
	constexpr std::string_view first_level_name = "World/004_Tutorial/Main";
	// the story lets the players create their hero there
	constexpr std::string_view first_expansion_level_name = "World/Exp_AstralPlane/Main";
	constexpr std::string_view first_expansion_point = "exp_astralplane_player_point";
	begin_hero();
	story_machine->start();
	raise("EngineStoryStarts", {std::string(engine_object)});
	if (first_level)
	{
		level_request = std::move(first_level);
		return;
	}
	const std::string wanted = formats::to_lower(setup.episode == world::Episode::EgoDraconis ? first_level_name : first_expansion_level_name);
	for (const auto& [name, point] : triggers.points)
	{
		if ((point.is_beginning || name == first_expansion_point) && formats::to_lower(point.level_directory) == wanted) level_request = LevelRequest{.level_directory = point.level_directory, .position = point.position, .yaw = to_yaw(point.direction)};
	}
	if (!level_request) throw std::runtime_error("The game has no place to begin");
}

void Game::enter(const world::Level& new_level)
{
	if (!level_request) return;
	const LevelRequest request = *std::exchange(level_request, std::nullopt);
	departure.reset();
	// out of a saved game, where the story knows it already
	const bool is_return = std::exchange(returns, false);
	const bool is_new = !is_return && !is_here(new_level.name);
	if (level && is_new)
	{
		const world::LevelName old = world::split_level(level_name);
		raise("EngineRegionEnded", {std::string(engine_object), old.region, old.part});
	}
	end_dialog(true);
	// they belong to where the players were, but the story may wait for their end
	for (const std::string& name : std::exchange(next_dialogs, {})) raise("EngineDialogEnds", {std::string(engine_object), name, int32_t(1)});
	level = &new_level;
	level_name = new_level.name;
	for_everyone([&] { finish_path(); });
	remarks.clear();
	for (Session& session : sessions)
	{
		session.open_container.reset();
		session.open_shrine = nullptr;
		session.trader.reset();
		session.workshop.reset();
		session.armed_version.reset();
	}
	// first what uses the others
	simulation.reset();
	navigation.reset();
	collision.reset();
	const auto measure = [](const char* part, const auto& function)
	{
		const profile::Scope scope(part);
		return function();
	};
	const std::shared_ptr<const sim::Geometry> geometry = measure("load: game/geometry", [&] { return std::make_shared<const sim::Geometry>(sim::build_geometry(new_level)); });
	navigation = std::make_unique<sim::Navigation>(geometry, setup.cache_directory);
	collision = measure("load: game/collision", [&] { return std::make_unique<sim::Collision>(*geometry); });
	simulation = std::make_unique<sim::Simulation>(*collision);
	// whoever has fallen has been carried here
	if (heroes.size() > 1)
	{
		for (rpg::Hero& hero : heroes)
		{
			if (hero.health <= 0.0f) hero.health = float(rpg::get_max_health(hero)) * 0.25f;
		}
	}
	const auto read = [this](const std::string& name) -> std::optional<std::string>
	{
		const formats::GameFiles::Entry* const entry = files.find("Scripts/" + name);
		return entry ? std::optional(read_script(files, *entry)) : std::nullopt;
	};
	std::vector<world::Character> characters = new_level.characters;
	for (world::Character& character : characters) equip(character);
	simulation->set_characters(std::make_unique<sim::Characters>(*collision, *navigation, sim::Characters::Setup{.level_directory = new_level.name, .characters = std::move(characters), .get_animation_times = setup.get_animation_times, .points = triggers.points, .paths = paths, .read_script = read, .factions = factions, .seed = setup.seed + tick_count}));
	const std::vector<std::optional<std::pair<glm::vec3, float>>> places = std::exchange(returning_places, {});
	for (std::size_t i = 0; i < heroes.size(); i++)
	{
		if (is_return && i < places.size() && places[i]) simulation->add_player(places[i]->first, places[i]->second);
		else simulation->add_player(find_place_beside(request.position + glm::vec3(0.0f, 0.0f, is_return ? 0.0f : 0.1f), request.yaw, i), request.yaw);
	}
	created_characters.clear();
	awake_encounters.clear();
	transformations.clear();
	// they stay behind
	if (!is_return) summons.clear();
	if (!is_return) revive_enemies(new_level);
	fit_levels();
	// what the story did to them while nobody was here
	std::vector<std::string> names;
	for (const auto& [name, record] : character_records) names.push_back(name);
	for (const std::string& name : names) update_character(name);
	bring_back_characters();
	add_copies();
	update_escorts();
	fit_levels();
	restore_item_places();
	for (const std::string& name : hidden_scenery) collision->set_solid("scenery/" + name, false);
	for (const world::Item& item : new_level.items)
	{
		const auto record = item_records.find(item.id);
		if (!is_item_visible(item) || (record != item_records.end() && record->second.is_open)) collision->set_solid("item/" + item.id, false);
	}
	place_breakables();
	// after loading, the story knows it already
	if (!is_return)
	{
		for (Registration& registration : registrations) registration.is_inside = false;
	}
	camera_shot.reset();
	burns.clear();
	stuns.clear();
	entered_traps.clear();
	if (is_new) lighting.clear();
	const world::LevelName name = world::split_level(level_name);
	wants_autosave = wants_autosave || is_new;
	if (is_new) raise("EngineRegionLoaded", {std::string(engine_object), name.region, name.part});
	if (std::exchange(arrives_as_dragon, false)) change_form();
}

std::string Game::get_player_name(std::size_t player)
{
	return player == 0 ? std::string(player_name) : std::format("{}/{}", player_name, player);
}

std::optional<std::size_t> Game::find_player(const std::string& name)
{
	if (!name.starts_with(player_name)) return std::nullopt;
	const std::string_view rest = std::string_view(name).substr(std::string_view(player_name).size());
	if (rest.empty()) return 0;
	std::size_t player = 0;
	const auto [end, error] = std::from_chars(rest.data() + 1, rest.data() + rest.size(), player);
	return rest.front() == '/' && error == std::errc() && end == rest.data() + rest.size() ? std::optional(player) : std::nullopt;
}

void Game::tick(std::span<const PlayerInput> inputs)
{
	if (!simulation || level_request) return;
	const PlayerInput first = inputs.empty() ? PlayerInput() : inputs.front();
	if (!videos.empty())
	{
		if (first.ends_video) end_video();
		return;
	}
	if (creation)
	{
		if (!first.look) return;
		set_hero_look(*first.look);
		return end_creation();
	}
	tick_count++;
	const auto get_input = [&](std::size_t player) { return player < inputs.size() ? inputs[player] : PlayerInput(); };
	const auto for_all = [&](const auto& function)
	{
		for (std::size_t i = 0; i < heroes.size(); i++)
		{
			const ActingGuard guard(*this, i);
			function(i);
		}
	};
	for_all([&](std::size_t i) { if (const PlayerInput input = get_input(i); input.command && !level_request) run_command(*input.command); });
	// how the others look is up to them; the first one has the creation for that
	for_all([&](std::size_t i) { if (const PlayerInput input = get_input(i); input.look && i > 0) set_hero_look(*input.look); });
	tick_departure();
	// the game only stands still while somebody trades if nobody else plays
	const bool is_alone = heroes.size() == 1;
	if (is_alone && (sessions.front().trader || sessions.front().workshop)) return;
	// what a player answers; nothing if it hasn't
	const auto find_answer = [&](const Message& asked, std::size_t player) -> std::optional<uint32_t>
	{
		const PlayerInput input = get_input(player);
		if (input.choice) return input.choice;
		// there is nothing to choose
		return asked.buttons.size() == 1 && !(asked.reward && !asked.reward->choices.empty()) && (input.skips || input.interacts) ? std::optional(0u) : std::nullopt;
	};
	// everybody waits for the answer
	if (message)
	{
		const ActingGuard guard(*this, message->player < heroes.size() ? message->player : 0);
		if (const std::optional<uint32_t> answer = find_answer(*message, acting)) answer_message(*answer);
		return;
	}
	const bool waits = is_alone && sessions.front().message;
	std::vector<bool> has_answered(heroes.size());
	for_all([&](std::size_t i)
	{
		if (!own().message) return;
		has_answered[i] = true;
		if (const std::optional<uint32_t> answer = find_answer(*own().message, i)) answer_own_message(*answer);
	});
	if (waits) return;
	// the story forgets to end some if the player does things in an unusual order
	constexpr uint64_t max_idle_ticks = 20 * sim::ticks_per_second;
	if (dialog || camera_shot || !remarks.empty()) cutscene_tick = tick_count;
	if (tick_count > cutscene_tick + max_idle_ticks) cutscene = false;
	const bool is_watching = dialog || cutscene || camera_shot;
	if (dialog)
	{
		// whoever has begun it
		const ActingGuard guard(*this, talker);
		const PlayerInput input = get_input(talker);
		if (input.choice)
		{
			if (*input.choice < dialog->get_choices().size() && dialog->get_dialog().lines[dialog->get_choices()[*input.choice]].reads_mind) add_sound({.kind = Sound::Kind::Event, .name = "Mindread_successful", .other_name = {}, .object = {}});
			dialog->choose(*input.choice);
		}
		else if (input.skips && dialog->can_skip()) dialog->skip();
	}
	// a key that has answered something does nothing else
	const auto can_act = [&](std::size_t i) { return !is_watching && !is_busy(i) && !has_answered[i]; };
	for (std::size_t i = 0; i < simulation->get_player_count(); i++) simulation->set_input(i, can_act(i) && !is_stunned(i) ? get_input(i).movement : sim::PlayerInput());
	const bool is_dragon_knight = global_events.contains("player_isdragonknight") || cheats.is_dragon_allowed;
	for (std::size_t i = 0; i < simulation->get_player_count(); i++)
	{
		simulation->set_high_jumps(i, is_dragon_knight);
		constexpr float slow_part = 0.45f;
		simulation->set_dragon_speed(i, staging.is_dragon_slow ? slow_part : 1.0f);
	}
	constexpr uint64_t patience_ticks = 2 * sim::ticks_per_second;
	for_all([&](std::size_t i)
	{
		tick_hero();
		const PlayerInput input = can_act(i) ? get_input(i) : PlayerInput();
		std::optional<WantedSkill>& wanted = own().wanted_skill;
		if (input.skill) wanted = WantedSkill{.slot = *input.skill, .end_tick = tick_count + patience_ticks};
		if (!can_act(i) || (wanted && tick_count > wanted->end_tick)) wanted.reset();
		if (wanted && !is_stunned(i) && use_skill(wanted->slot, input.movement.aim)) wanted.reset();
		tick_jump_attack(input);
		tick_dragon(input);
	});
	tick_item_moves();
	{
		const profile::Scope scope("tick: simulation");
		simulation->tick();
	}
	for (const auto& [player, number] : simulation->take_casts())
	{
		const ActingGuard guard(*this, player);
		perform_skill(own().cast_skill, number);
	}
	handle_reports();
	for_all([&](std::size_t)
	{
		const sim::PlayerState& state = own_state();
		if (std::exchange(own().was_swimming, state.is_swimming) == state.is_swimming || !state.is_swimming) return;
		end_hiding();
		add_effect({.name = "WaterSplash", .position = {state.position.x, state.position.y, collision->find_water_height(state.position).value_or(state.position.z)}});
		add_sound({.kind = Sound::Kind::Event, .name = "Player_FallInWater", .other_name = own_hero().is_female ? "HumanFemale_FallInWater" : "HumanMale_FallInWater", .object = get_own_name()});
	});
	const profile::Scope scope("tick: rest of the game");
	tick_magic();
	tick_buildings();
	for_all([&](std::size_t) { tick_hiding(); tick_auras(); });
	tick_help();
	constexpr uint64_t strength_interval = 15;
	if (tick_count % strength_interval == 0)
	{
		fit_levels();
		strengthen_enemies();
	}
	tick_creature();
	tick_dialogs();
	tick_timers();
	tick_areas();
	tick_traps();
	tick_burns();
	tick_encounters();
	tick_watchers();
	for_all([&](std::size_t i)
	{
		Session& session = own();
		constexpr float max_distance = max_interaction_distance * 1.5f;
		const glm::vec3 position = own_state().position;
		if (is_watching || glm::distance(session.open_container_position, position) > max_distance) session.open_container.reset();
		if (is_watching || glm::distance(session.open_shrine_position, position) > max_distance) session.open_shrine = nullptr;
		if (can_act(i) && get_input(i).interacts && !level_request) interact(i);
	});
}

void Game::end_camera_shot()
{
	const std::string text = std::exchange(camera_shot_text, {});
	camera_shot.reset();
	if (!text.empty()) raise("EngineTextEvent", {std::string(engine_object), text});
}

glm::mat4 Game::get_item_transform(const world::Item& item) const
{
	glm::mat4 transform = item.transform;
	const auto record = item_records.find(item.id);
	if (record != item_records.end() && record->second.position) transform[3] = glm::vec4(*record->second.position, 1.0f);
	return transform;
}

void Game::tick_timers()
{
	if (std::exchange(has_loaded, false)) raise("EngineLoadingSaveGameFinished", {std::string(engine_object)});
	if (countdown && tick_count >= countdown->end_tick)
	{
		const std::string name = std::exchange(countdown, std::nullopt)->name;
		raise("EngineCountDownTimerFinished", {std::string(engine_object), name});
		// some rules don't care which one it was
		raise("EngineCountDownTimerFinished", {std::string(engine_object)});
	}
	for (Session& session : sessions)
	{
		if (tick_count >= session.notice_end_tick) session.notice.clear();
	}
	if ((camera_shot || !camera_shot_text.empty()) && tick_count >= camera_shot_end_tick) end_camera_shot();
	for (std::size_t i = 0; i < later_events.size();)
	{
		if (tick_count < later_events[i].tick)
		{
			i++;
			continue;
		}
		LaterEvent event = std::move(later_events[i]);
		later_events.erase(later_events.begin() + std::ptrdiff_t(i));
		raise(event.name, std::move(event.parameters));
	}
	for (std::size_t i = 0; i < timers.size();)
	{
		if (tick_count < timers[i].end_tick)
		{
			i++;
			continue;
		}
		const std::string name = std::move(timers[i].name);
		timers.erase(timers.begin() + std::ptrdiff_t(i));
		// in the intro, they are about whoever has just chosen a way
		const ActingGuard guard(*this, is_intro() && last_chooser < heroes.size() ? last_chooser : acting);
		raise("EngineTimerFinished", {std::string(engine_object), name});
	}
	if (hint_name.empty() || tick_count < hint_end_tick) return;
	hint.clear();
	raise("EngineSubtitleEnded", {std::string(engine_object), std::exchange(hint_name, {})});
}

void Game::reset_markers()
{
	known_markers.clear();
	for (const world::Marker& marker : map_data.markers)
	{
		if (marker.is_known) known_markers.insert(marker.name);
	}
}

void Game::discover_markers()
{
	constexpr float max_distance = 25.0f;
	constexpr uint64_t interval = sim::ticks_per_second / 2;
	if (tick_count % interval != 0) return;
	const auto is_near = [&](glm::vec2 place)
	{
		for (std::size_t i = 0; i < simulation->get_player_count(); i++)
		{
			if (glm::distance(place, glm::vec2(simulation->get_player(i).position)) <= max_distance) return true;
		}
		return false;
	};
	for (const world::Marker& marker : map_data.markers)
	{
		if (marker.belongs_to_story || !is_near(marker.position) || !is_here(marker.level_directory)) continue;
		// those that the story has closed stay hidden
		if (marker.kind == "WaypointShrine" && std::ranges::any_of(map_data.shrines, [&](const world::Shrine& shrine) { return shrine.marker == marker.name && closed_shrines.contains(shrine.item); })) continue;
		known_markers.insert(marker.name);
	}
}

void Game::tick_areas()
{
	discover_markers();
	// the feet may be a bit below the lower end of the area
	constexpr glm::vec3 offset(0.0f, 0.0f, 0.5f);
	struct Event
	{
		std::string name;
		story::Tuple parameters;
		// who has come in; what follows is meant for this one
		std::optional<std::size_t> player;
	};
	std::vector<Event> events;
	for (Registration& registration : registrations)
	{
		const auto area = triggers.areas.find(registration.area);
		if (area == triggers.areas.end() || !is_here(area->second.level_directory)) continue;
		bool is_inside = false;
		std::optional<std::size_t> visitor;
		if (registration.character == player_name)
		{
			// one of them is enough
			for (std::size_t i = 0; i < simulation->get_player_count() && !visitor; i++)
			{
				if (area->second.contains(simulation->get_player(i).position + offset)) visitor = i;
			}
			is_inside = visitor.has_value();
		}
		else if (const std::optional<std::size_t> character = find_character(registration.character)) is_inside = area->second.contains(simulation->get_characters()->get_state(*character).position + offset);
		if (is_inside == registration.is_inside) continue;
		registration.is_inside = is_inside;
		if (is_inside && registration.character == player_name && area->second.kind == world::Area::Kind::Checkpoint) wants_autosave = true;
		events.emplace_back(is_inside ? "CharacterInTrigger" : "CharacterLeavesTrigger", story::Tuple{"CHARACTER_" + registration.character, "TRIGGER_" + registration.area}, visitor);
	}
	// the rules may register others
	for (Event& event : events)
	{
		std::optional<ActingGuard> guard;
		if (event.player) guard.emplace(*this, *event.player);
		raise(event.name, std::move(event.parameters));
	}
}

void Game::handle_reports()
{
	sim::Characters& characters = *simulation->get_characters();
	for (const sim::Characters::Report& report : characters.take_reports())
	{
		switch (report.kind)
		{
			case sim::Characters::Report::Kind::OrderDone:
				if (!report.text.empty()) raise("CharacterTextEvent", {"CHARACTER_" + characters.get_source(report.character).name, report.text});
				break;
			case sim::Characters::Report::Kind::Dialog: begin_remark(report.text); break;
			case sim::Characters::Report::Kind::Event: set_event(formats::to_lower(report.text), report.value); break;
			case sim::Characters::Report::Kind::Blow: handle_blow(report); break;
			case sim::Characters::Report::Kind::Death: handle_death(report); break;
			case sim::Characters::Report::Kind::Condition: afflict_player(std::size_t(report.victim), *report.condition); break;
			case sim::Characters::Report::Kind::Break: destroy_container(report.text); break;
			case sim::Characters::Report::Kind::Healing:
			{
				// others heal a part of all health
				const ActingGuard guard(*this, std::size_t(report.victim));
				rpg::Hero& hero = own_hero();
				if (!is_dead(acting)) hero.health = std::min(hero.health + float(rpg::get_max_health(hero)) * report.blow.damage, float(rpg::get_max_health(hero)));
				add_player_effect("Healing_Impact");
				break;
			}
		}
	}
	for (sim::Effect& effect : characters.take_effects())
	{
		const bool is_carried = effect.carrier >= sim::first_character_id;
		add_effect({.name = std::move(effect.name), .carrier = is_carried ? Effect::Carrier::Character : Effect::Carrier::None, .object = is_carried ? formats::to_lower(characters.get_source(std::size_t(effect.carrier - sim::first_character_id)).name) : std::string(), .position = effect.position, .yaw = effect.yaw, .end = effect.end});
	}
	for (std::string& problem : characters.take_problems()) problems.push_back(std::move(problem));
}

void Game::set_event(const std::string& name, bool value)
{
	if (value) global_events.insert(name);
	else global_events.erase(name);
	raise(value ? "EventGlobalEventSet" : "EventGlobalEventCleared", {"EVENT_" + name});
	if (simulation) simulation->get_characters()->raise_event(name, value);
}

DialogPlayer::Flags Game::make_flags(const std::string& dialog_name)
{
	// those that belong to the dialog begin with a number
	const auto is_own = [](const std::string& flag) { return flag.contains(';'); };
	const std::string key = formats::to_lower(dialog_name);
	return {.is_set = [this, is_own, key](const std::string& flag)
	{
		if (is_own(flag)) return dialog_flags[key].contains(flag);
		// everybody has an own way
		const rpg::Path own_path = heroes[talker].path;
		const std::optional<rpg::Path> path = find_path(flag);
		if (path && (is_intro() || (own_path != rpg::Path::None && own_path != rpg::Path::Finished))) return own_path == *path;
		return global_events.contains(formats::to_lower(flag));
	}, .set = [this, is_own, key](const std::string& flag, bool value)
	{
		if (!is_own(flag))
		{
			if (const std::optional<rpg::Path> path = find_path(flag); path && value && is_intro()) choose_path(*path);
			set_event(formats::to_lower(flag), value);
		}
		else if (value) dialog_flags[key].insert(flag);
		else dialog_flags[key].erase(flag);
	}, .can_read_minds = [this] { return rpg::get_skill_level(heroes[talker], mind_reading) > 0; }};
}

const std::string& Game::find_character_name(const DialogPlayer& player, const std::string& speaker) const
{
	const auto actor = player.get_dialog().cast.find(speaker);
	return actor == player.get_dialog().cast.end() ? speaker : actor->second;
}

std::optional<Game::Speaker> Game::find_speaker(const std::string& speaker) const
{
	return dialog ? find_speaker(*dialog, speaker) : std::nullopt;
}

std::optional<std::size_t> Game::find_actor(const DialogPlayer& player, const std::string& speaker) const
{
	return find_character(formats::to_lower(find_character_name(player, speaker)));
}

std::optional<glm::vec3> Game::find_place(const Sound& sound) const
{
	if (!simulation || !level) return std::nullopt;
	if (sound.is_item)
	{
		const auto item = std::ranges::find(level->items, sound.object, &world::Item::id);
		return item == level->items.end() ? std::nullopt : std::optional(glm::vec3(get_item_transform(*item)[3]));
	}
	if (const std::optional<std::size_t> player = find_player(sound.object); player && *player < simulation->get_player_count()) return simulation->get_player(*player).position;
	const std::optional<std::size_t> character = find_character(sound.object);
	return character ? std::optional(simulation->get_characters()->get_state(*character).position) : std::nullopt;
}

std::optional<Game::EffectPlace> Game::find_place(const Effect& effect) const
{
	if (!simulation || !level) return std::nullopt;
	const glm::vec3 offset(0.0f, 0.0f, effect.height);
	switch (effect.carrier)
	{
		case Effect::Carrier::None: break;
		case Effect::Carrier::Character:
		{
			if (const std::optional<std::size_t> player = find_player(effect.object); player && *player < simulation->get_player_count()) return EffectPlace{.position = simulation->get_player(*player).position + offset, .yaw = simulation->get_player(*player).yaw};
			const std::optional<std::size_t> character = find_character(effect.object);
			if (!character || !simulation->get_characters()->get_state(*character).is_on_stage) return std::nullopt;
			const sim::CharacterState& state = simulation->get_characters()->get_state(*character);
			return EffectPlace{.position = state.position + offset, .yaw = state.yaw};
		}
		case Effect::Carrier::Item:
		{
			const auto item = std::ranges::find(level->items, effect.object, &world::Item::id);
			if (item == level->items.end() || !is_item_visible(*item)) return std::nullopt;
			return EffectPlace{.position = glm::vec3(get_item_transform(*item)[3]) + offset};
		}
		case Effect::Carrier::Trigger:
		{
			const world::Point* const point = find_point(effect.object);
			if (!point || !is_here(point->level_directory)) return std::nullopt;
			return EffectPlace{.position = point->position + offset, .yaw = std::atan2(point->direction.x, point->direction.y)};
		}
	}
	return EffectPlace{.position = effect.position + offset, .yaw = effect.yaw};
}

void Game::add_effect(Effect effect)
{
	// nobody may look
	constexpr std::size_t max_count = 200;
	if (!effect.name.empty() && effects.size() < max_count) effects.push_back(std::move(effect));
}

void Game::add_lasting_effect(Effect effect, std::string ending)
{
	const auto is_same = [&](const LastingEffect& other) { return other.effect.name == effect.name && other.effect.carrier == effect.carrier && other.effect.object == effect.object; };
	if (!effect.name.empty() && std::ranges::none_of(lasting_effects, is_same)) lasting_effects.push_back({.effect = std::move(effect), .ending = std::move(ending)});
}

void Game::stop_effects(Effect::Carrier carrier, const std::string& object)
{
	std::erase_if(lasting_effects, [&](const LastingEffect& lasting)
	{
		if (lasting.effect.carrier != carrier || lasting.effect.object != object) return false;
		Effect ending = lasting.effect;
		ending.name = lasting.ending;
		add_effect(std::move(ending));
		return true;
	});
}

std::optional<Game::Speaker> Game::find_speaker(const DialogPlayer& player, const std::string& speaker) const
{
	if (!simulation) return std::nullopt;
	const std::string& name = find_character_name(player, speaker);
	if (formats::to_lower(name) == player_name) return Speaker{.position = simulation->get_player(talker).position, .yaw = simulation->get_player(talker).yaw};
	const std::optional<std::size_t> character = find_character(name);
	if (!character) return std::nullopt;
	return Speaker{.position = simulation->get_characters()->get_state(*character).position, .yaw = simulation->get_characters()->get_wanted_yaw(*character)};
}

void Game::begin_dialog(const std::string& name)
{
	// the one that leads out of the intro
	if (is_intro() && formats::to_lower(name) == "tut_rhode_outro" && !can_leave_intro()) return;
	// scenes tell their characters to talk even if they already do
	if (dialog && formats::to_lower(dialog->get_dialog().name) == formats::to_lower(name)) return;
	std::optional<world::Dialog> source = world::load_dialog(files, setup.episode, name);
	if (!source)
	{
		problems.push_back(std::format("There is no dialog {}", name));
		// the story may wait for it
		raise("EngineDialogEnds", {std::string(engine_object), name, int32_t(0)});
		return;
	}
	const bool is_scene = source->is_scene();
	if (source->is_automated && !is_scene) return begin_remark(name);
	if (dialog && (is_scene || dialog->get_dialog().is_scene()))
	{
		if (!std::ranges::contains(next_dialogs, name)) next_dialogs.push_back(name);
		return;
	}
	world::load_voice_lengths(files, *source);
	end_dialog(true);
	const bool turns_characters = source->turns_characters;
	raise("EngineDialogStarts", {std::string(engine_object), name});
	// the host if the story begins it on its own
	talker = acting;
	for (std::size_t i = 0; i < sessions.size(); i++) close_windows(i);
	dialog = std::make_unique<DialogPlayer>(std::move(*source), make_flags(name));
	// those in a scene do what the story tells them
	if (!simulation || is_scene) return;
	sim::Characters& characters = *simulation->get_characters();
	// whoever is closest is the one that the player looks at
	float distance = max_interaction_distance * 2.0f;
	for (const auto& [speaker, actor] : dialog->get_dialog().cast)
	{
		const std::optional<std::size_t> character = find_character(actor);
		if (!character) continue;
		const glm::vec3 way = characters.get_state(*character).position - own_state().position;
		if (turns_characters && glm::length(way) < distance && glm::length(glm::vec2(way)) > 0.01f)
		{
			distance = glm::length(way);
			simulation->turn_player(acting, to_yaw(way));
		}
		characters.hold(*character, true);
		if (turns_characters) characters.look_at(*character, own_state().position);
		held_characters.push_back(*character);
	}
}

void Game::begin_remark(const std::string& name)
{
	// one after the other, or they would repeat themselves
	if (std::ranges::any_of(remarks, [&](const std::unique_ptr<DialogPlayer>& remark) { return formats::to_lower(remark->get_dialog().name) == formats::to_lower(name); })) return;
	std::optional<world::Dialog> source = world::load_dialog(files, setup.episode, name);
	if (!source)
	{
		problems.push_back(std::format("There is no dialog {}", name));
		return;
	}
	source->is_automated = true;
	world::load_voice_lengths(files, *source);
	raise("EngineDialogStarts", {std::string(engine_object), name});
	remarks.push_back(std::make_unique<DialogPlayer>(std::move(*source), make_flags(name)));
}

void Game::end_dialog(bool is_broken_off)
{
	if (!dialog) return;
	const std::string name = dialog->get_dialog().name;
	dialog.reset();
	if (simulation)
	{
		for (const std::size_t character : held_characters) simulation->get_characters()->hold(character, false);
	}
	held_characters.clear();
	add_sound({.kind = Sound::Kind::Event, .name = "Stop_Mindread", .other_name = {}, .object = {}});
	raise("EngineDialogEnds", {std::string(engine_object), name, int32_t(is_broken_off ? 1 : 0)});
}

void Game::tick_dialogs()
{
	if (!dialog && !next_dialogs.empty())
	{
		const std::string name = std::move(next_dialogs.front());
		next_dialogs.pop_front();
		begin_dialog(name);
	}
	if (dialog)
	{
		const ActingGuard guard(*this, talker);
		dialog->tick(sim::seconds_per_tick);
		perform_actions(*dialog);
		if (dialog->is_over()) end_dialog(false);
		else show_dialog_animations();
	}
	for (std::size_t i = 0; i < remarks.size();)
	{
		remarks[i]->tick(sim::seconds_per_tick);
		perform_actions(*remarks[i]);
		if (!remarks[i]->is_over())
		{
			i++;
			continue;
		}
		const std::string name = remarks[i]->get_dialog().name;
		remarks.erase(remarks.begin() + std::ptrdiff_t(i));
		raise("EngineDialogEnds", {std::string(engine_object), name, int32_t(0)});
	}
}

void Game::perform_actions(DialogPlayer& player)
{
	using Kind = world::Dialog::Action::Kind;
	const std::vector<world::Dialog::Action> actions = player.take_actions();
	if (!simulation) return;
	sim::Characters& characters = *simulation->get_characters();
	for (const world::Dialog::Action& action : actions)
	{
		const std::string name = formats::to_lower(find_character_name(player, action.speaker));
		if (action.kind == Kind::Effect)
		{
			add_effect({.name = action.target, .carrier = Effect::Carrier::Character, .object = name, .height = action.height});
			continue;
		}
		if (action.kind == Kind::Show || action.kind == Kind::Hide)
		{
			if (name != player_name) set_character_on_stage(name, action.kind == Kind::Show);
			continue;
		}
		const std::optional<std::size_t> character = find_character(name);
		if (!character && name != player_name) continue;
		const glm::vec3 position = character ? characters.get_state(*character).position : own_state().position;
		const auto turn = [&](glm::vec3 way)
		{
			if (glm::length(glm::vec2(way)) < 0.01f) return;
			if (!character) simulation->turn_player(acting, to_yaw(way));
			else if (std::ranges::contains(held_characters, *character)) characters.look_at(*character, position + way);
			// what the story has told it is more important
			else if (!characters.has_order(*character)) characters.order_turn(*character, to_yaw(way));
		};
		if (action.kind == Kind::LookAtCharacter)
		{
			if (const std::optional<Speaker> other = find_speaker(player, action.target)) turn(other->position - position);
			continue;
		}
		const world::Point* const point = find_point(action.target);
		if (!point || !is_here(point->level_directory)) continue;
		if (action.kind == Kind::LookAtPoint) turn(point->position - position);
		else if (action.kind == Kind::TurnLikePoint) turn(point->direction);
		else move_character(name, action.target);
	}
}

void Game::show_dialog_animations()
{
	sim::Characters& characters = *simulation->get_characters();
	const bool is_scene = dialog->get_dialog().is_scene();
	for (const auto& [speaker, actor] : dialog->get_dialog().cast)
	{
		const std::optional<std::size_t> character = find_character(actor);
		if (!character) continue;
		const std::string animation = dialog->find_animation(speaker);
		if (is_scene)
		{
			// the story moves them around as well, so they only stand still for an animation
			const bool is_held = std::ranges::contains(held_characters, *character);
			const bool should_be_held = !animation.empty() && !characters.has_order(*character);
			if (should_be_held != is_held)
			{
				characters.hold(*character, should_be_held);
				if (should_be_held) held_characters.push_back(*character);
				else std::erase(held_characters, *character);
			}
			if (!should_be_held) continue;
		}
		else if (!std::ranges::contains(held_characters, *character)) continue;
		if (animation != characters.get_state(*character).animation) characters.show_animation(*character, animation);
	}
}

void Game::show_message(Message next)
{
	next.player = dialog ? talker : acting;
	if (message) next_messages.push_back(std::move(next));
	else message = std::move(next);
}

void Game::show_notice(std::string text)
{
	constexpr uint64_t ticks = 3 * sim::ticks_per_second;
	// several things that are found together
	const bool goes_on = tick_count < own().notice_end_tick && text.starts_with('+') && own().notice.starts_with('+') && std::ranges::count(own().notice, '\n') < 6;
	own().notice = goes_on ? own().notice + "\n" + text : std::move(text);
	own().notice_end_tick = tick_count + ticks;
}

void Game::answer_message(uint32_t button)
{
	if (button >= message->buttons.size()) return;
	const std::string name = message->name;
	message.reset();
	if (!next_messages.empty())
	{
		message = std::move(next_messages.front());
		next_messages.pop_front();
	}
	raise("EngineMessageBoxClosed", {std::string(engine_object), name, int32_t(button)});
}

void Game::show_own_message(Message next)
{
	next.player = acting;
	if (own().message) own().next_messages.push_back(std::move(next));
	else own().message = std::move(next);
}

void Game::answer_own_message(uint32_t button)
{
	Session& session = own();
	if (button >= session.message->buttons.size()) return;
	const bool is_offer = session.message->reward && !session.message->reward->choices.empty();
	session.message.reset();
	if (!session.next_messages.empty())
	{
		session.message = std::move(session.next_messages.front());
		session.next_messages.pop_front();
	}
	if (is_offer) take_offer(1u << button);
}

std::optional<Target> Game::find_target(std::size_t player) const
{
	if (!simulation || dialog || cutscene || camera_shot || is_dead(player)) return std::nullopt;
	const sim::PlayerState& state = simulation->get_player(player);
	if (state.is_dragon) return std::nullopt;
	const glm::vec3 position = state.position;
	const glm::vec2 view(std::sin(state.yaw), std::cos(state.yaw));
	std::optional<Target> nearest;
	float distance = max_interaction_distance;
	const auto consider = [&](Target target, glm::vec3 place, float max_height)
	{
		const glm::vec3 way = place - position;
		// what is in front counts more
		const float length = glm::length(glm::vec2(way));
		const float side = length > 0.01f ? glm::dot(glm::vec2(way) / length, view) : 1.0f;
		const float value = length * (1.25f - 0.25f * side) + std::max(std::abs(way.z) - max_height, 0.0f);
		if (value >= distance) return;
		distance = value;
		nearest = target;
	};
	// those who need help come first
	for (std::size_t i = 0; i < heroes.size(); i++)
	{
		if (i != player && is_dead(i)) consider({.kind = Target::Kind::Player, .index = i}, simulation->get_player(i).position, 1.0f);
	}
	if (nearest) return nearest;
	const auto is_empty_for = [&](const std::string& container)
	{
		const std::vector<rpg::ItemStack>* const contents = find_contents(player, container);
		return !contents || contents->empty();
	};
	const sim::Characters& characters = *simulation->get_characters();
	for (std::size_t i = 0; i < characters.get_count(); i++)
	{
		const sim::CharacterState& other = characters.get_state(i);
		const bool can_talk = !other.is_dead && !other.is_fighting && !get_dialog_name(i).empty() && !characters.are_enemies(sim::CharacterId(player), sim::Characters::to_id(i));
		if (other.is_on_stage && (can_talk || (other.is_dead && has_loot(player, i)))) consider({.kind = Target::Kind::Character, .index = i}, other.position, 1.0f);
	}
	for (std::size_t i = 0; i < level->items.size(); i++)
	{
		const world::Item& item = level->items[i];
		// scenery with a name that nobody can do anything with
		if (has_remains(player, item)) consider({.kind = Target::Kind::Item, .index = i}, glm::vec3(get_item_transform(item)[3]), 1.5f);
		if (!is_item_visible(item) || !(item.can_pick_up || item.type == "Container" || item.type == "Door" || item.type == "Ladder" || (item.can_be_used && item.belongs_to_story))) continue;
		const auto record = item_records.find(item.id);
		// the origin of some doors is at their top
		const bool is_empty = record != item_records.end() && item.type == "Container" && record->second.has_treasure && is_empty_for(item.id);
		const bool is_open = record != item_records.end() && record->second.is_open;
		if (is_empty || is_open || (record != item_records.end() && !record->second.can_be_used)) continue;
		// a platform may have taken it along
		glm::vec3 place(record != item_records.end() && record->second.position ? *record->second.position : glm::vec3(item.transform[3]));
		// one can get onto a ladder at both ends
		if (const auto ladder = ladders.find(i); ladder != ladders.end()) place = position.z > (ladder->second.first.z + ladder->second.second.z) / 2.0f ? ladder->second.second : ladder->second.first;
		// and some end above the floor or below it
		consider({.kind = Target::Kind::Item, .index = i}, place, item.type == "Ladder" ? 3.5f : 2.0f);
	}
	std::size_t number = 0;
	for (const auto& [id, bag] : dropped_bags)
	{
		if (is_here(bag.level_directory)) consider({.kind = Target::Kind::DroppedBag, .index = number}, bag.position, 1.0f);
		number++;
	}
	return nearest;
}

bool Game::is_busy(std::size_t player) const
{
	return sessions.at(player).trader || sessions.at(player).workshop || sessions.at(player).message;
}

void Game::close_windows(std::size_t player)
{
	const ActingGuard guard(*this, player);
	Session& session = own();
	session.open_container.reset();
	session.open_shrine = nullptr;
	session.workshop.reset();
	if (std::exchange(session.trader, std::nullopt)) raise("EngineTradeWindowClosed", {std::string(engine_object)});
}

glm::vec3 Game::find_place_beside(glm::vec3 position, float yaw, std::size_t number) const
{
	constexpr float distance = 1.1f;
	constexpr float body_radius = 0.35f;
	const glm::vec3 chest(0.0f, 0.0f, 1.0f);
	if (number == 0) return position;
	// to the right, to the left and behind, where there is room
	for (std::size_t i = 0; i < 8; i++)
	{
		constexpr std::array<float, 8> turns{0.5f, -0.5f, 1.0f, 0.75f, -0.75f, 0.25f, -0.25f, 0.0f};
		const float turn = yaw + turns[(i + number - 1) % turns.size()] * std::numbers::pi_v<float>;
		const glm::vec3 direction(std::sin(turn), std::cos(turn), 0.0f);
		if (collision->cast_sphere(position + chest, body_radius, direction, distance)) continue;
		// and where there is a floor
		const std::optional<float> floor = collision->cast_ray(position + chest + direction * distance, glm::vec3(0.0f, 0.0f, -1.0f), 2.0f);
		if (floor) return position + chest + direction * distance - glm::vec3(0.0f, 0.0f, *floor - 0.1f);
	}
	return position;
}

std::unique_ptr<sim::Simulation> Game::make_predictor() const
{
	std::unique_ptr<sim::Simulation> predictor = std::make_unique<sim::Simulation>(*collision);
	predictor->add_player(simulation->get_player(0).position, 0.0f);
	predictor->set_high_jumps(0, global_events.contains("player_isdragonknight") || cheats.is_dragon_allowed);
	return predictor;
}

std::size_t Game::add_player(rpg::Hero hero)
{
	const bool is_new = hero.level == 1 && hero.experience == 0 && hero.inventory.get_bag().empty() && hero.inventory.get_worn().empty();
	heroes.push_back(std::move(hero));
	sessions.emplace_back();
	{
		const ActingGuard guard(*this, heroes.size() - 1);
		if (is_new)
		{
			begin_hero();
			if (setup.episode == world::Episode::FlamesOfVengeance) begin_experienced();
			else if (!is_intro()) equip_hero();
			if (rpg::get_skill_level(heroes.front(), mind_reading) > 0) rpg::give_skill_level(own_hero(), skill_data, mind_reading, 1);
		}
		finish_path();
		// whoever comes is well rested
		rpg::update_bonuses(own_hero(), item_data);
		own_hero().health = float(rpg::get_max_health(own_hero()));
		own_hero().mana = float(rpg::get_max_mana(own_hero()));
	}
	burns.resize(heroes.size());
	stuns.resize(heroes.size());
	const std::size_t player = heroes.size() - 1;
	if (simulation)
	{
		const sim::PlayerState& host = simulation->get_player(0);
		simulation->add_player(find_place_beside(host.position, host.yaw, player), host.yaw);
	}
	return player;
}

void Game::interact(std::size_t player)
{
	const std::optional<Target> target = find_target(player);
	if (!target) return;
	if (target->kind == Target::Kind::Player)
	{
		if (sessions[player].helped == target->index) return;
		sessions[player].helped = target->index;
		sessions[player].help_tick = tick_count;
		return;
	}
	if (target->kind == Target::Kind::DroppedBag)
	{
		const auto bag = std::next(dropped_bags.begin(), std::ptrdiff_t(target->index));
		own().open_container = bag->first;
		own().open_container_position = bag->second.position;
		return;
	}
	if (target->kind == Target::Kind::Character && simulation->get_characters()->get_state(target->index).is_dead) loot(target->index);
	else if (target->kind == Target::Kind::Character) begin_dialog(get_dialog_name(target->index));
	// the lock is broken as well
	else if (has_remains(player, level->items[target->index])) open(level->items[target->index]);
	else use_item(level->items[target->index]);
}

bool Game::is_item_visible(const world::Item& item) const
{
	if (item.type == world::building_type) return is_building_visible(item.id);
	const auto record = item_records.find(item.id);
	if (record == item_records.end()) return true;
	// those that can't open visibly are gone then
	const bool is_gone = record->second.is_open && !(level && level->find_animation(std::size_t(&item - level->items.data()), "opening"));
	return record->second.is_on_stage.value_or(true) && record->second.owner.empty() && !is_gone && !record->second.is_destroyed;
}

std::vector<Game::QuestEntry> Game::get_quests() const
{
	std::vector<QuestEntry> entries;
	for (const auto& [name, status] : quest_log)
	{
		const auto quest = quests.find(name);
		if (quest != quests.end()) entries.push_back({.quest = &quest->second, .status = quest->second.find_status(status)});
	}
	return entries;
}

std::vector<std::string> Game::take_problems()
{
	std::vector<std::string> all = std::exchange(problems, {});
	for (std::string& problem : story_machine->take_problems()) all.push_back(std::move(problem));
	return all;
}

bool Game::is_here(const std::string& level_directory) const
{
	return level && formats::to_lower(level_directory) == formats::to_lower(level_name);
}

const world::Point* Game::find_point(const std::string& name) const
{
	const auto point = triggers.points.find(formats::to_lower(name));
	return point == triggers.points.end() ? nullptr : &point->second;
}

std::optional<std::size_t> Game::find_character(const std::string& name) const
{
	if (!simulation) return std::nullopt;
	const std::optional<std::size_t> character = simulation->get_characters()->find_index(name);
	return character && simulation->get_characters()->get_state(*character).is_on_stage ? character : std::nullopt;
}

std::string Game::get_dialog_name(std::size_t character) const
{
	const world::Character& source = simulation->get_characters()->get_source(character);
	const auto record = character_records.find(formats::to_lower(source.name));
	return record != character_records.end() && record->second.dialog ? *record->second.dialog : source.dialog;
}

void Game::update_character(const std::string& name)
{
	const auto found = character_records.find(name);
	if (!simulation || found == character_records.end()) return;
	const CharacterRecord& record = found->second;
	sim::Characters& characters = *simulation->get_characters();
	std::optional<std::size_t> character = characters.find_index(name);
	const bool is_elsewhere = record.place && !is_here(record.place->level_directory);
	if (!character)
	{
		const auto source = all_characters.find(name);
		if (!record.place || is_elsewhere || source == all_characters.end()) return;
		world::Character added = source->second;
		equip(added);
		character = characters.add(std::move(added));
	}
	const bool is_body = characters.get_state(*character).is_dead;
	// whoever died earlier isn't there anymore
	characters.set_on_stage(*character, record.is_on_stage.value_or(true) && !is_elsewhere && (!record.is_dead || is_body));
	if (record.is_dead && !is_body && !is_elsewhere && record.is_on_stage.value_or(true))
	{
		// unless it still has something that the story gave to it
		const auto body = item_records.find(get_body_id(name));
		if (body == item_records.end() || std::ranges::all_of(body->second.contents, [](const rpg::ItemStack& stack) { return stack.name.empty(); })) return;
		sim::CharacterMemory memory = characters.remember(*character);
		memory.position = body->second.position.value_or(memory.position);
		memory.is_dead = true;
		characters.restore(*character, memory);
		characters.set_on_stage(*character, true);
	}
	if (is_elsewhere || record.is_dead) return;
	characters.set_can_attack(*character, record.can_attack);
	characters.set_can_be_attacked(*character, record.can_be_attacked);
	characters.set_can_be_hurt(*character, record.can_be_hurt);
	characters.set_can_die(*character, record.can_die);
	apply_attitudes(*character, record);
	if (record.place) characters.teleport(*character, record.place->position, record.place->yaw);
	if (record.script && formats::to_lower(*record.script) != formats::to_lower(characters.get_source(*character).script)) characters.set_script(*character, *record.script);
	characters.set_speeds(*character, record.walking_speed, record.running_speed);
	if (record.is_fixed) characters.set_fixed(*character, *record.is_fixed);
	if (!record.leader.empty()) follow_leader(*character, record.leader);
}

void Game::move_character(const std::string& name, const std::string& point_name)
{
	const world::Point* const point = find_point(point_name);
	if (!point)
	{
		problems.push_back(std::format("There is no point {} for {}", point_name, name));
		return;
	}
	const LevelRequest place{.level_directory = point->level_directory, .position = point->position, .yaw = to_yaw(point->direction)};
	if (name == player_name)
	{
		// the story wants to have all of them there
		if (is_here(point->level_directory))
		{
			for (std::size_t i = 0; i < heroes.size(); i++) simulation->move_player(i, find_place_beside(place.position, place.yaw, i), place.yaw);
		}
		else level_request = place;
		return;
	}
	character_records[name].place = place;
	update_character(name);
}
} // namespace game
