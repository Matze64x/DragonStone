#include "tools/review.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <exception>
#include <format>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <print>
#include <ranges>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "formats/text.hpp"
#include "game/game.hpp"
#include "model/character_library.hpp"
#include "model/loader.hpp"
#include "world/dialogs.hpp"
#include "world/items.hpp"
#include "world/level.hpp"
#include "world/triggers.hpp"

namespace
{
class Reviewer
{
public:
	Reviewer(const formats::GameFiles& files, const formats::CharacterCatalog& catalog, world::Episode episode) : files(files), catalog(catalog), episode(episode), triggers(world::load_triggers(files, episode)), textures(files), library(files, catalog, textures) {}

	void play_scene(const std::string& first_level, std::string_view commands, float seconds)
	{
		std::optional<world::Level> level;
		game::Game game(files, {.episode = episode, .seed = 1, .get_animation_times = [this](const std::string& file) { return get_animation_times(file); }, .has_interface = true});
		game::LevelRequest place{.level_directory = first_level};
		for (const auto& [point_name, point] : triggers.points)
		{
			if (point.is_beginning && formats::to_lower(point.level_directory) == formats::to_lower(first_level)) place.position = point.position;
		}
		game.start(place);
		game.get_cheats().is_invulnerable = true;
		std::vector<std::string> waiting;
		for (const auto part : std::views::split(commands, ',')) waiting.emplace_back(part.begin(), part.end());
		std::size_t next = 0;
		int pause = 3 * sim::ticks_per_second;
		bool kills = false;
		std::string followed;
		bool defends = false;
		// who does what the commands say
		std::size_t player = 0;
		std::string wanted_choice;
		std::string last_message;
		bool was_dead = false;
		std::string last_dialog;
		std::set<std::string> known_remarks;
		std::map<std::string, std::string> quests;
		bool had_countdown = false;
		const auto tell = [&](int tick, const std::string& text) { std::println("{:7.1f} s  {}", float(tick) * sim::seconds_per_tick, text); };
		for (int tick = 0; float(tick) * sim::seconds_per_tick < seconds; tick++)
		{
			if (game.get_level_request())
			{
				const std::string name = game.get_level_request()->level_directory;
				tell(tick, std::format("LEVEL {}", name));
				level = world::load_level(files, catalog, episode, name, textures);
				game.enter(*level);
				continue;
			}
			if (const std::string* const video = game.get_video())
			{
				tell(tick, std::format("VIDEO {}", *video));
				game.end_video();
			}
			if (game.get_creation()) game.end_creation();
			const bool is_busy = game.get_dialog() || game.get_message(0) || game.is_cutscene() || game.get_camera_shot();
			if (const game::DialogPlayer* const dialog = game.get_dialog(); dialog && dialog->get_dialog().name != last_dialog)
			{
				last_dialog = dialog->get_dialog().name;
				tell(tick, std::format("DIALOG {}", last_dialog));
			}
			else if (!dialog) last_dialog.clear();
			for (const auto& remark : game.get_remarks())
			{
				if (known_remarks.insert(remark->get_dialog().name).second) tell(tick, std::format("REMARK {}", remark->get_dialog().name));
			}
			for (const game::Game::QuestEntry& entry : game.get_quests())
			{
				const std::string status = entry.status ? entry.status->name + ": " + entry.status->summary : std::string();
				std::string& known = quests[entry.quest->name];
				if (known == status) continue;
				known = status;
				tell(tick, std::format("QUEST {}: {}", entry.quest->name, status.substr(0, 100)));
			}
			if (std::exchange(had_countdown, game.get_countdown().has_value()) != had_countdown) tell(tick, had_countdown ? std::format("COUNTDOWN of {:.0f} s", *game.get_countdown()) : "the countdown is over");
			if (game.is_story_over()) return tell(tick, "THE END");
			if (kills && !is_busy && tick % sim::ticks_per_second == 0) game.kill_enemies(150.0f);
			if (pause > 0 && !is_busy) pause--;
			else if (next < waiting.size() && !is_busy)
			{
				const std::string& command = waiting[next++];
				tell(tick, std::format("> {}", command));
				if (command == "kill") kills = true;
				else if (command == "spare") kills = false;
				else if (command.starts_with("destroy "))
				{
					sim::Characters& characters = *game.get_simulation()->get_characters();
					for (std::size_t i = 0; i < characters.get_count(); i++)
					{
						if (characters.get_source(i).name.contains(command.substr(8))) characters.kill(i, 0);
					}
				}
				else if (command.starts_with("travel ")) game.request_level({.level_directory = command.substr(7)});
				else if (command == "count")
				{
					const sim::Characters& characters = *game.get_simulation()->get_characters();
					int people = 0;
					int buildings = 0;
					for (std::size_t i = 0; i < characters.get_count(); i++)
					{
						if (!characters.get_state(i).is_on_stage || characters.get_state(i).is_dead) continue;
						// only dragons fight with buildings
						if (characters.get_source(i).building) buildings++;
						else if (characters.are_enemies(0, sim::Characters::to_id(i))) people++;
					}
					tell(tick, std::format("{} enemies and {} buildings", people, buildings));
				}
				else if (const int wait = std::atoi(command.c_str()); wait > 0) pause = wait * sim::ticks_per_second;
				else if (command.starts_with("talk ")) talk_to(game, player, command.substr(5));
				else if (command == "who")
				{
					tell_who(game);
					constexpr float max_door_distance = 80.0f;
					for (const world::Item& item : level->items)
					{
						const glm::vec3 position(item.transform[3]);
						const float distance = glm::distance(position, game.get_simulation()->get_player(0).position);
						if (item.type == "Door" && distance < max_door_distance) std::println("           door {} at {:.0f},{:.0f},{:.0f}, {:.0f} m away, to {}", item.id, position.x, position.y, position.z, distance, item.destination);
					}
				}
				else if (command.starts_with("follow ")) followed = command.substr(7);
				else if (command.starts_with("defend "))
				{
					followed = command.substr(7);
					defends = true;
				}
				else if (command.starts_with("level ")) game.set_hero_level(std::atoi(command.c_str() + 6));
				else if (command.starts_with("go ")) go_to(game, player, command.substr(3));
				else if (command.starts_with("at "))
				{
					glm::vec3 position(0.0f);
					std::istringstream(command.substr(3)) >> position.x >> position.y >> position.z;
					game.get_simulation()->move_player(player, position, 0.0f);
				}
				else if (command == "join") game.add_player({});
				else if (command.starts_with("player ")) player = std::min(std::size_t(std::max(std::atoi(command.c_str() + 7), 0)), game.get_player_count() - 1);
				else if (command.starts_with("choose ")) wanted_choice = command.substr(7);
				else if (command == "heroes")
				{
					for (std::size_t i = 0; i < game.get_player_count(); i++)
					{
						const rpg::Hero& hero = game.get_hero(i);
						tell(tick, std::format("hero {}: level {}, stats {} {} {} {} {}, {} points, way {}", i, hero.level, hero.stats.vitality, hero.stats.strength, hero.stats.dexterity, hero.stats.intelligence, hero.stats.spirit, hero.stat_points, int(hero.path)));
						for (const auto& [slot, stack] : hero.inventory.get_worn()) std::println("           {} in {}", stack.prototype, slot);
						for (const auto& [name, skill_level] : hero.skills) std::println("           {} {}", name, skill_level);
					}
				}
				else if (command == "where")
				{
					const sim::PlayerState& state = game.get_simulation()->get_player(0);
					tell(tick, std::format("the hero {} at {:.1f} {:.1f} {:.1f}", state.is_swimming ? "swims" : state.is_on_ground ? "stands" : "falls", state.position.x, state.position.y, state.position.z));
				}
				else game.send_story_command(command);
			}
			if (!followed.empty()) follow(game, followed, tick, defends);
			const std::string message = game.get_message(0) ? game.get_message(0)->text : std::string();
			if (std::exchange(last_message, message) != message && !message.empty()) tell(tick, std::format("MESSAGE {}", message.substr(0, 100)));
			if (std::exchange(was_dead, game.is_dead(0)) != was_dead) tell(tick, was_dead ? "GAME OVER" : "the player lives again");
			game::PlayerInput input{.skips = true, .choice = find_choice(game, wanted_choice)};
			if (defends)
			{
				input.movement = defend(game, followed);
				// the balls of fire and the bombs, in turn
				constexpr std::array<uint32_t, 4> slots{6, 0, 7, 0};
				if (input.movement.attacks && tick % 40 == 0) input.skill = slots[std::size_t(tick / 40) % slots.size()];
			}
			if (!wanted_choice.empty() && game.get_dialog())
			{
				const std::vector<std::size_t>& choices = game.get_dialog()->get_choices();
				for (std::size_t i = 0; i < choices.size(); i++) tell(tick, std::format("{} {}", int(i) == *input.choice ? "ANSWER" : "      ", game.get_dialog()->get_dialog().lines[choices[i]].text));
			}
			// everybody answers and skips; only the one who talks matters
			game.tick(std::vector<game::PlayerInput>(game.get_player_count(), input));
		}
		const sim::PlayerState& state = game.get_simulation()->get_player(0);
		std::println("The time is over at {:.1f},{:.1f},{:.1f} in {}{}", state.position.x, state.position.y, state.position.z, level->name, state.is_dragon ? " as a dragon" : "");
	}

	void review_level(const std::string& name)
	{
		game::Game game(files, {.episode = episode, .seed = 1, .get_animation_times = [this](const std::string& file) { return get_animation_times(file); }});
		game::LevelRequest place{.level_directory = name};
		for (const auto& [point_name, point] : triggers.points)
		{
			if (point.is_beginning && formats::to_lower(point.level_directory) == formats::to_lower(name)) place.position = point.position;
		}
		game.start(place);
		const world::Level level = world::load_level(files, catalog, episode, name, textures);
		game.enter(level);
		game.get_cheats().is_invulnerable = true;
		finish_talk(game);
		std::println("== {}", name);
		if (game.get_level_request()) return std::println("  LEFT the story sends the player to {} at once", game.get_level_request()->level_directory);
		review_doors(game, level);
		review_people(game);
	}

private:
	const formats::GameFiles& files;
	const formats::CharacterCatalog& catalog;
	world::Episode episode;
	world::Triggers triggers;
	model::TextureCache textures;
	model::CharacterLibrary library;
	std::unordered_map<std::string, std::shared_ptr<const sim::AnimationTimes>> animation_times;
	std::map<std::string, std::vector<world::Item>> items_by_level;

	std::shared_ptr<const sim::AnimationTimes> get_animation_times(const std::string& file)
	{
		const auto [times, is_new] = animation_times.try_emplace(file);
		if (is_new && !file.empty()) times->second = std::make_shared<const sim::AnimationTimes>(sim::read_animation_times(library.load(file)->animations->get_animations()));
		return times->second;
	}

	const std::vector<world::Item>& get_items(const std::string& level_directory)
	{
		const auto [items, is_new] = items_by_level.try_emplace(formats::to_lower(level_directory));
		std::vector<std::string> problems;
		if (is_new) items->second = world::load_items(files, episode, level_directory, problems);
		return items->second;
	}

	// stays next to somebody and tells how it is
	static void follow(game::Game& game, const std::string& name, int tick, bool leads)
	{
		constexpr int interval = 20 * sim::ticks_per_second;
		const sim::Characters& characters = *game.get_simulation()->get_characters();
		const std::optional<std::size_t> character = characters.find_index(name);
		if (!character) return;
		const sim::CharacterState& state = characters.get_state(*character);
		// whoever defends clears the way before
		constexpr float lead = 130.0f;
		glm::vec3 ahead(0.0f);
		float ahead_distance = std::numeric_limits<float>::max();
		if (leads)
		{
			for (const game::Game::Waypoint& waypoint : game.list_waypoints())
			{
				const float distance = glm::distance(waypoint.position, state.position);
				if (distance >= ahead_distance) continue;
				ahead_distance = distance;
				ahead = waypoint.direction * lead;
			}
		}
		game.get_simulation()->move_player(0, state.position + ahead + glm::vec3(0.0f, 0.0f, characters.get_source(*character).height + 10.0f), state.yaw);
		if (tick % interval != 0) return;
		int enemies = 0;
		for (std::size_t i = 0; i < characters.get_count(); i++) enemies += characters.get_state(i).is_fighting && !characters.get_state(i).is_dead && characters.are_enemies(sim::Characters::to_id(*character), sim::Characters::to_id(i));
		std::println("{:7.1f} s  {} has {:.0f} of {:.0f} at {:.0f},{:.0f},{:.0f}; {} enemies fight{}", float(tick) * sim::seconds_per_tick, name, state.health, state.max_health, state.position.x, state.position.y, state.position.z, enemies, state.is_dead ? "; it is dead" : "");
		for (std::size_t i = 0; i < characters.get_count(); i++)
		{
			const sim::CharacterState& enemy = characters.get_state(i);
			if (enemy.is_fighting && !enemy.is_dead && characters.are_enemies(sim::Characters::to_id(*character), sim::Characters::to_id(i))) std::println("           {} with {:.0f} of {:.0f}, {:.0f} m away", characters.get_source(i).name, enemy.health, enemy.max_health, glm::distance(enemy.position, state.position));
		}
	}

	// shoots at whatever fights and is closest to somebody
	static sim::PlayerInput defend(game::Game& game, const std::string& name)
	{
		const sim::Characters& characters = *game.get_simulation()->get_characters();
		const std::optional<std::size_t> character = characters.find_index(name);
		if (!character) return {};
		const glm::vec3 position = characters.get_state(*character).position;
		std::optional<glm::vec3> target;
		constexpr float range = 230.0f;
		float target_distance = std::numeric_limits<float>::max();
		const glm::vec3 player = game.get_simulation()->get_player(0).position;
		for (std::size_t i = 0; i < characters.get_count(); i++)
		{
			const sim::CharacterState& state = characters.get_state(i);
			const float distance = glm::distance(state.position, position);
			if (state.is_dead || !state.is_on_stage || (!state.is_fighting && !characters.get_source(i).building) || distance >= target_distance || glm::distance(state.position, player) > range || !characters.are_enemies(0, sim::Characters::to_id(i))) continue;
			target_distance = distance;
			target = state.position + glm::vec3(0.0f, 0.0f, characters.get_source(i).height * 0.5f);
		}
		if (!target) return {};
		return {.attacks = true, .aim = *target - game.get_simulation()->get_player(0).position};
	}

	static void tell_who(game::Game& game)
	{
		constexpr float max_distance = 80.0f;
		const sim::Characters& characters = *game.get_simulation()->get_characters();
		for (std::size_t i = 0; i < characters.get_count(); i++)
		{
			const sim::CharacterState& state = characters.get_state(i);
			const float distance = glm::distance(state.position, game.get_simulation()->get_player(0).position);
			if (!state.is_on_stage || distance > max_distance) continue;
			std::println("           {} at {:.0f},{:.0f},{:.0f}, {:.0f} m away{}{}{}", characters.get_source(i).name, state.position.x, state.position.y, state.position.z, distance, state.is_dead ? ", dead" : "", characters.are_enemies(0, sim::Characters::to_id(i)) ? ", an enemy" : "", state.is_fighting ? ", fights" : "");
		}
	}

	// The answer with the text; there may be several, separated by "|", of which the first ones are better. Without any, the last one, which usually says goodbye.
	static int find_choice(const game::Game& game, const std::string& texts)
	{
		if (!game.get_dialog() || texts.empty()) return 0;
		const std::vector<std::size_t>& choices = game.get_dialog()->get_choices();
		const auto contains = [&](std::size_t choice, std::string_view text) { return game.get_dialog()->get_dialog().lines[choices[choice]].text.contains(text); };
		for (const auto part : std::views::split(texts, '|'))
		{
			for (std::size_t i = 0; i < choices.size(); i++)
			{
				if (contains(i, std::string_view(part.begin(), part.end()))) return int(i);
			}
		}
		for (std::size_t i = choices.size(); i > 0; i--)
		{
			if (!contains(i - 1, "[MindRead]")) return int(i - 1);
		}
		return 0;
	}

	// into an area or to a point of the story
	void go_to(game::Game& game, std::size_t player, const std::string& name) const
	{
		const auto point = triggers.points.find(formats::to_lower(name));
		const auto area = triggers.areas.find(formats::to_lower(name));
		glm::vec3 place(0.0f);
		if (point != triggers.points.end()) place = point->second.position;
		else if (area != triggers.areas.end())
		{
			for (const glm::vec2& corner : area->second.corners) place += glm::vec3(corner, 0.0f) / float(area->second.corners.size());
			place.z = (area->second.bottom + area->second.top) / 2.0f;
		}
		else return std::println("           there is no {}", name);
		game.get_simulation()->move_player(player, place, 0.0f);
	}

	static void talk_to(game::Game& game, std::size_t player, const std::string& name)
	{
		sim::Characters& characters = *game.get_simulation()->get_characters();
		const std::optional<std::size_t> character = characters.find_index(name);
		if (!character) return std::println("           there is no {}", name);
		game.get_simulation()->move_player(player, characters.get_state(*character).position + glm::vec3(0.0f, -1.2f, 0.1f), 0.0f);
		const auto target = game.find_target(player);
		if (!target || target->kind != game::Target::Kind::Character || target->index != *character) return std::println("           {} can't be talked to ({})", name, game.get_dialog_name(*character));
		std::vector<game::PlayerInput> inputs(game.get_player_count());
		inputs[player].interacts = true;
		game.tick(inputs);
	}

	static void finish_talk(game::Game& game)
	{
		constexpr int max_ticks = 4000;
		for (int i = 0; i < max_ticks && !game.get_level_request(); i++)
		{
			const bool is_busy = game.get_dialog() || game.get_message(0) || game.is_cutscene() || game.get_camera_shot() || game.get_video() || game.get_creation();
			if (!is_busy) return;
			if (game.get_video()) game.end_video();
			if (game.get_creation()) game.end_creation();
			const game::PlayerInput input{.skips = true, .choice = 0};
			game.tick(std::span(&input, 1));
		}
	}

	void review_doors(const game::Game& game, const world::Level& level)
	{
		constexpr float max_distance = 10.0f;
		for (const world::Item& door : level.items)
		{
			if (door.type != "Door" || door.destination.empty()) continue;
			const std::string label = std::format("{}{}{}", door.name, game.is_item_visible(door) ? "" : " (hidden)", door.is_locked ? " (locked)" : "");
			const auto point = triggers.points.find(formats::to_lower(door.destination));
			if (point == triggers.points.end())
			{
				std::println("  DOOR {} leads to {}, which doesn't exist", label, door.destination);
				continue;
			}
			// some places have two doors, one for each part of the story
			std::string closest = "none";
			float distance = std::numeric_limits<float>::max();
			bool leads_back = false;
			for (const world::Item& other : get_items(point->second.level_directory))
			{
				if (other.type != "Door" || other.destination.empty() || other.id == door.id) continue;
				const float other_distance = glm::distance(glm::vec3(other.transform[3]), point->second.position);
				const auto back = triggers.points.find(formats::to_lower(other.destination));
				if (other_distance < distance)
				{
					distance = other_distance;
					closest = std::format("{} at {:.1f} m, to {}", other.name, distance, back == triggers.points.end() ? "nowhere" : back->second.level_directory);
				}
				if (back == triggers.points.end() || other_distance > max_distance || formats::to_lower(back->second.level_directory) != formats::to_lower(level.name)) continue;
				leads_back = leads_back || glm::distance(back->second.position, glm::vec3(door.transform[3])) < max_distance;
			}
			if (leads_back) std::println("  ok {} -> {}", label, point->second.level_directory);
			else std::println("  ONE-WAY {} -> {} in {}; closest door there: {}", label, door.destination, point->second.level_directory, closest);
		}
	}

	void review_people(game::Game& game)
	{
		sim::Characters* characters = game.get_simulation()->get_characters();
		std::map<std::string, int> enemies;
		std::set<std::string> fighting;
		// others may begin without anybody near them
		for (int i = 0; i < 3 * sim::ticks_per_second && !game.get_level_request(); i++) game.tick({});
		finish_talk(game);
		if (game.get_level_request()) return std::println("  LEFT the story sends the player to {}", game.get_level_request()->level_directory);
		const std::size_t count = characters->get_count();
		for (std::size_t i = 0; i < count; i++)
		{
			const world::Character& source = characters->get_source(i);
			const std::string dialog = game.get_dialog_name(i);
			if (!characters->get_state(i).is_on_stage || characters->get_state(i).is_dead) continue;
			const bool is_enemy = characters->are_enemies(0, sim::Characters::to_id(i));
			if (is_enemy) enemies[source.faction]++;
			if (dialog.empty()) continue;
			std::string problem;
			try
			{
				if (!world::load_dialog(files, episode, dialog)) problem = "it doesn't exist";
			}
			catch (const std::exception& e)
			{
				problem = e.what();
			}
			if (!problem.empty()) std::println("  DIALOG {} of {}: {}", dialog, source.name, problem);
			if (is_enemy) std::println("  ENEMY {} ({}) has something to say: {}", source.name, source.faction, dialog);
			if (is_enemy) continue;
			// stand next to it for a while
			game.get_simulation()->move_player(0, characters->get_state(i).position + glm::vec3(0.0f, -1.5f, 0.2f), 0.0f);
			for (int j = 0; j < sim::ticks_per_second && !game.get_level_request(); j++) game.tick({});
			finish_talk(game);
			if (game.get_level_request()) return std::println("  LEFT next to {}: the story sends the player to {}", source.name, game.get_level_request()->level_directory);
			if (game.get_simulation()->get_characters() != characters) return;
			if (!characters->are_enemies(0, sim::Characters::to_id(i)) && characters->get_state(i).is_on_stage)
			{
				// it may have gone on
				const sim::CharacterState& state = characters->get_state(i);
				game.get_simulation()->move_player(0, state.position + glm::vec3(0.0f, -1.2f, 0.0f), 0.0f);
				if (!game.find_target(0)) std::println("  SILENT {} has {} to say, but can't be talked to:{}{}{}", source.name, game.get_dialog_name(i).empty() ? "nothing anymore" : game.get_dialog_name(i), state.is_fighting ? " it fights" : "", state.is_dead ? " it is dead" : "", game.is_dead(0) ? " the player is dead" : "");
			}
			else if (characters->get_state(i).is_on_stage) std::println("  TURNS {} becomes an enemy when the player stands next to it", source.name);
			for (std::size_t j = 0; j < characters->get_count(); j++)
			{
				if (characters->get_state(j).is_fighting && !characters->are_enemies(0, sim::Characters::to_id(j)) && fighting.insert(characters->get_source(j).name).second) std::println("  FIGHTS {} ({}), who isn't an enemy, near {}", characters->get_source(j).name, characters->get_source(j).faction, source.name);
			}
			if (characters->get_state(i).is_dead) std::println("  DIES {} while the player stands there", source.name);
		}
		std::string summary;
		for (const auto& [faction, number] : enemies) summary += std::format(" {} x {}", number, faction);
		std::println("  {} characters; enemies:{}", count, summary.empty() ? " none" : summary);
	}
};
} // namespace

void play_scene(const formats::GameFiles& files, const std::string& level_name, std::string_view commands, float seconds)
{
	const formats::CharacterCatalog catalog = model::load_character_catalog(files);
	Reviewer(files, catalog, world::get_episode(level_name)).play_scene(level_name, commands, seconds);
}

void review(const formats::GameFiles& files, std::string_view text)
{
	const formats::CharacterCatalog catalog = model::load_character_catalog(files);
	for (const world::Episode episode : {world::Episode::EgoDraconis, world::Episode::FlamesOfVengeance})
	{
		std::optional<Reviewer> reviewer;
		for (const std::string& name : world::find_levels(files))
		{
			if (world::get_episode(name) != episode || !formats::to_lower(name).contains(formats::to_lower(text))) continue;
			if (!reviewer) reviewer.emplace(files, catalog, episode);
			reviewer->review_level(name);
		}
	}
}
