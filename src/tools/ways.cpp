#include "tools/ways.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <format>
#include <limits>
#include <map>
#include <numbers>
#include <optional>
#include <print>
#include <set>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <variant>
#include <vector>

#include "formats/osiris.hpp"
#include "formats/text.hpp"
#include "game/game.hpp"
#include "model/loader.hpp"
#include "sim/collision.hpp"
#include "sim/geometry.hpp"
#include "world/level.hpp"
#include "world/maps.hpp"
#include "world/triggers.hpp"

namespace
{
// a little smaller than a player, as the directions are coarse
constexpr float body_radius = 0.28f;
constexpr float body_height = 1.7f;
constexpr float step_height = 0.45f;
constexpr float low_jump_height = 2.1f;
constexpr float high_jump_height = 4.3f;
constexpr float swimming_depth = 1.3f;
constexpr float max_fall = 80.0f;
constexpr float reach = 2.8f;
// beyond that, there are only mountains
constexpr float max_remoteness = 32.0f;
constexpr std::size_t max_node_count = 6'000'000;
// with more, it takes too long to look for the gaps
constexpr std::size_t max_explained_count = 250'000;

struct StoryNames
{
	// everything that the story mentions in its calls and facts, in lower case
	std::unordered_set<std::string> all;
	// points that are named together with an item, or to which the player is sent
	std::unordered_map<std::string, std::vector<std::string>> points_of_items;
	std::vector<std::string> player_points;
	// an area, and where it leads to
	std::vector<std::pair<std::string, std::string>> teleporters;
	// areas that wait for the player
	std::set<std::string> player_areas;
};

StoryNames read_names(const formats::OsirisStory& story)
{
	StoryNames names;
	const auto add = [&](const formats::OsirisStory::Call& call)
	{
		std::vector<std::string> items;
		std::vector<std::string> points;
		bool has_player = false;
		for (const formats::OsirisStory::Parameter& parameter : call.parameters)
		{
			const std::string* const text = std::get_if<std::string>(&parameter.value);
			if (!text) continue;
			const std::string name = formats::to_lower(*text);
			has_player = has_player || name == "character_player";
			names.all.insert(name);
			if (name.starts_with("item_")) items.push_back(name.substr(5));
			if (name.starts_with("trigger_")) points.push_back(name.substr(8));
		}
		for (const std::string& item : items) names.points_of_items[item].append_range(points);
		const std::string call_name = formats::to_lower(call.name);
		if (has_player && call_name.contains("teleport")) names.player_points.append_range(points);
		if (call_name.contains("teleport") && points.size() == 2) names.teleporters.emplace_back(points[0], points[1]);
		if (has_player && call_name == "triggerregisterforcharacter") names.player_areas.insert_range(points);
	};
	for (const formats::OsirisStory::Goal& goal : story.goals)
	{
		for (const formats::OsirisStory::Call& call : goal.init_calls) add(call);
		for (const formats::OsirisStory::Call& call : goal.exit_calls) add(call);
	}
	for (const formats::OsirisStory::Node& node : story.nodes)
	{
		if (const auto* const rule = std::get_if<formats::OsirisStory::Rule>(&node))
		{
			for (const formats::OsirisStory::Call& call : rule->calls) add(call);
		}
	}
	return names;
}

// all places that one can get to
class Walker
{
public:
	Walker(const sim::Collision& collision, const std::vector<glm::vec3>& places, bool jumps_high) : collision(collision), jump_height(jumps_high ? high_jump_height : low_jump_height)
	{
		// landscapes are wide, dungeons are narrow
		constexpr float landscape_size = 500.0f;
		glm::vec3 low(std::numeric_limits<float>::max());
		glm::vec3 high(std::numeric_limits<float>::lowest());
		for (const glm::vec3& place : places)
		{
			low = glm::min(low, place);
			high = glm::max(high, place);
		}
		stride = std::max(high.x - low.x, high.y - low.y) > landscape_size ? 1.0f : 0.5f;
		for (const glm::vec3& place : places) known_ground.insert(make_key(glm::floor(place / cell_size)));
	}

	void begin_at(glm::vec3 position)
	{
		// some arrive in the air
		if (const auto feet = find_ground(position + glm::vec3(0.0f, 0.0f, 0.5f), 10.0f)) add(*feet);
	}
	// on something that isn't there yet, such as an elevator
	void begin_in_air(glm::vec3 position) { add(position + glm::vec3(0.0f, 0.0f, 0.3f)); }
	// everything has to be tried again, as something isn't in the way anymore
	void try_again_near(glm::vec3 position, float distance)
	{
		const glm::ivec3 low(glm::floor((position - distance) / bucket_size));
		const glm::ivec3 high(glm::floor((position + distance) / bucket_size));
		for (int x = low.x; x <= high.x; x++)
		{
			for (int y = low.y; y <= high.y; y++)
			{
				for (int z = low.z; z <= high.z; z++)
				{
					const auto bucket = buckets.find(make_key({x, y, z}));
					if (bucket == buckets.end()) continue;
					for (const uint32_t i : bucket->second) open_nodes.push_back(nodes[i]);
				}
			}
		}
	}
	void walk()
	{
		while (!open_nodes.empty() && nodes.size() < max_node_count)
		{
			const std::vector<glm::vec3> current = std::move(open_nodes);
			open_nodes.clear();
			constexpr std::size_t thread_count = 6;
			std::array<std::vector<glm::vec3>, thread_count> found;
			const auto expand = [&](std::size_t thread)
			{
				for (std::size_t i = thread; i < current.size(); i += thread_count) step(current[i], found[thread]);
			};
			if (current.size() < 100)
			{
				for (std::size_t i = 0; i < thread_count; i++) expand(i);
			}
			else
			{
				std::vector<std::jthread> threads;
				for (std::size_t i = 0; i < thread_count; i++) threads.emplace_back(expand, i);
			}
			for (const std::vector<glm::vec3>& places : found)
			{
				for (const glm::vec3& place : places) add(place);
			}
		}
	}
	// the closest place from which one could use something there
	std::optional<glm::vec3> find_near(glm::vec3 position, float max_distance, float max_height) const
	{
		std::optional<glm::vec3> best;
		const glm::ivec3 middle(glm::floor(position / bucket_size));
		for (int x = -1; x <= 1; x++)
		{
			for (int y = -1; y <= 1; y++)
			{
				for (int z = -1; z <= 1; z++)
				{
					const auto bucket = buckets.find(make_key(middle + glm::ivec3(x, y, z)));
					if (bucket == buckets.end()) continue;
					for (const uint32_t i : bucket->second)
					{
						const glm::vec3 way = nodes[i] - position;
						if (glm::length(glm::vec2(way)) > max_distance || std::abs(way.z) > max_height) continue;
						if (!best || glm::length(way) < glm::distance(*best, position)) best = nodes[i];
					}
				}
			}
		}
		return best;
	}
	const std::vector<glm::vec3>& get_nodes() const { return nodes; }

private:
	static constexpr float bucket_size = 4.0f;
	static constexpr float cell_size = max_remoteness;

	const sim::Collision& collision;
	float jump_height = low_jump_height;
	float stride = 0.5f;
	std::unordered_set<uint64_t> known_ground;
	std::unordered_set<uint64_t> visited;
	std::vector<glm::vec3> nodes;
	std::vector<glm::vec3> open_nodes;
	std::unordered_map<uint64_t, std::vector<uint32_t>> buckets;

	static uint64_t make_key(glm::ivec3 cell)
	{
		constexpr uint64_t mask = (1u << 21) - 1;
		return (uint64_t(cell.x) & mask) << 42 | (uint64_t(cell.y) & mask) << 21 | (uint64_t(cell.z) & mask);
	}
	void add(glm::vec3 feet)
	{
		if (!visited.insert(make_key({int(std::floor(feet.x / stride)), int(std::floor(feet.y / stride)), int(std::round(feet.z))})).second) return;
		buckets[make_key(glm::floor(feet / bucket_size))].push_back(uint32_t(nodes.size()));
		nodes.push_back(feet);
		open_nodes.push_back(feet);
	}
	bool is_near_places(glm::vec3 position) const
	{
		const glm::ivec3 middle(glm::floor(position / cell_size));
		for (int x = -1; x <= 1; x++)
		{
			for (int y = -1; y <= 1; y++)
			{
				for (int z = -1; z <= 1; z++)
				{
					if (known_ground.contains(make_key(middle + glm::ivec3(x, y, z)))) return true;
				}
			}
		}
		return false;
	}
	// where somebody comes to stand who falls from there
	std::optional<glm::vec3> find_ground(glm::vec3 feet, float max_distance) const
	{
		const std::optional<float> distance = collision.cast_sphere(feet + glm::vec3(0.0f, 0.0f, body_radius + 0.02f), body_radius, glm::vec3(0.0f, 0.0f, -1.0f), max_distance);
		if (!distance) return std::nullopt;
		glm::vec3 ground = feet - glm::vec3(0.0f, 0.0f, *distance - 0.02f);
		if (const std::optional<float> surface = collision.find_water_height(ground); surface && *surface - ground.z > swimming_depth) ground.z = std::min(feet.z, *surface - swimming_depth);
		return ground;
	}
	bool is_free(glm::vec3 feet, glm::vec3 direction, float distance) const
	{
		return !collision.cast_sphere(feet + glm::vec3(0.0f, 0.0f, body_radius + 0.02f), body_radius, direction, distance) && !collision.cast_sphere(feet + glm::vec3(0.0f, 0.0f, body_height - body_radius), body_radius, direction, distance);
	}
	bool is_steep(glm::vec3 feet, glm::vec3 direction) const
	{
		constexpr float half_width = 0.15f;
		constexpr float max_rise = 1.3f;
		const auto measure = [&](float distance) { return collision.cast_ray(feet + glm::vec3(0.0f, 0.0f, 0.6f) + direction * distance, glm::vec3(0.0f, 0.0f, -1.0f), 1.6f); };
		const auto front = measure(half_width);
		const auto middle = measure(0.0f);
		const auto back = measure(-half_width);
		// on stairs, only one of the halves rises
		return front && middle && back && (*back - *middle) / half_width > max_rise && (*middle - *front) / half_width > max_rise;
	}
	void step(glm::vec3 feet, std::vector<glm::vec3>& found) const
	{
		constexpr int direction_count = 8;
		if (!is_near_places(feet)) return;
		// how high one can jump there
		const std::optional<float> ceiling = collision.cast_sphere(feet + glm::vec3(0.0f, 0.0f, body_height - body_radius), body_radius, glm::vec3(0.0f, 0.0f, 1.0f), jump_height);
		const float jump = ceiling ? std::max(*ceiling - 0.05f, 0.0f) : jump_height;
		for (int i = 0; i < direction_count; i++)
		{
			const float angle = float(i) * 2.0f * std::numbers::pi_v<float> / float(direction_count);
			const glm::vec3 direction(std::sin(angle), std::cos(angle), 0.0f);
			const float lift = std::min(step_height, jump);
			const glm::vec3 lifted = feet + glm::vec3(0.0f, 0.0f, lift);
			if (is_free(lifted, direction, stride))
			{
				const std::optional<glm::vec3> ground = find_ground(lifted + direction * stride, max_fall);
				if (ground && !is_steep(*ground, direction)) found.push_back(*ground);
				if (ground && ground->z > feet.z - 1.2f * stride) continue;
			}
			// over a gap or onto something
			const glm::vec3 top = feet + glm::vec3(0.0f, 0.0f, jump);
			for (const float distance : {0.5f, 1.0f, 2.0f, 3.0f, 5.0f, 7.0f})
			{
				if (!is_free(top, direction, distance)) break;
				const std::optional<glm::vec3> ground = find_ground(top + direction * distance, max_fall);
				if (ground && !is_steep(*ground, direction)) found.push_back(*ground);
			}
		}
	}
};

class Surveyor
{
public:
	Surveyor(const formats::GameFiles& files, const formats::CharacterCatalog& catalog, world::Episode episode) : files(files), catalog(catalog), episode(episode), triggers(world::load_triggers(files, episode)), map_data(world::load_map_data(files, episode)), textures(files), known_items(world::load_known_items(files, episode).kinds)
	{
		const formats::GameFiles::Entry* const entry = files.find(world::get_episode_directory(episode) + "/story/story.div.osi");
		if (entry) names = read_names(formats::read_osiris(files.read(*entry)));
		std::vector<std::string> problems;
		for (const std::string& name : world::find_levels(files))
		{
			if (world::get_episode(name) != episode) continue;
			for (const world::Item& item : world::load_items(files, episode, name, problems))
			{
				if (!item.destination.empty()) entrances[formats::to_lower(item.destination)] = formats::to_lower(name);
			}
		}
	}

	void survey(const std::string& name)
	{
		game::Game game(files, {.episode = episode, .seed = 1, .get_animation_times = {}});
		const auto start = std::chrono::steady_clock::now();
		const std::string lower_name = formats::to_lower(name);
		std::vector<glm::vec3> arrivals;
		const auto add_arrival = [&](const std::string& point_name)
		{
			const auto point = triggers.points.find(formats::to_lower(point_name));
			if (point != triggers.points.end() && formats::to_lower(point->second.level_directory) == lower_name) arrivals.push_back(point->second.position);
		};
		for (const auto& [point_name, point] : triggers.points)
		{
			if (point.is_beginning) add_arrival(point_name);
		}
		for (const auto& [destination, source] : entrances)
		{
			if (source != lower_name) add_arrival(destination);
		}
		for (const world::Shrine& shrine : map_data.shrines) add_arrival(shrine.point);
		for (const std::string& point : names.player_points) add_arrival(point);
		std::println("== {}", name);
		if (arrivals.empty()) return std::println("  NOWHERE to arrive");

		game.start(game::LevelRequest{.level_directory = name, .position = arrivals.front()});
		const world::Level level = world::load_level(files, catalog, episode, name, textures);
		game.enter(level);
		const sim::Geometry geometry = sim::build_geometry(level);
		sim::Collision collision(geometry);
		for (const world::Item& item : level.items)
		{
			if (!game.is_item_visible(item)) collision.set_solid("item/" + item.id, false);
			else if (const glm::vec3 way(game.get_item_transform(item)[3] - item.transform[3]); glm::length(way) > 0.0f) collision.move("item/" + item.id, way);
		}
		for (const world::Placement& placement : level.placements)
		{
			const std::string id = formats::to_lower(placement.name);
			if (!id.empty() && !game.is_scenery_visible(id)) collision.set_solid("scenery/" + id, false);
		}

		std::vector<glm::vec3> places = geometry.places;
		for (const auto& [point_name, point] : triggers.points)
		{
			if (formats::to_lower(point.level_directory) == lower_name) places.push_back(point.position);
		}
		// one becomes a Dragon Knight in the valley
		const bool jumps_high = episode == world::Episode::FlamesOfVengeance || !(lower_name.contains("brokenvalley_2") || lower_name.contains("tutorial") || lower_name.contains("dreamscene"));
		Walker walker(collision, places, jumps_high);
		for (const glm::vec3& arrival : arrivals) walker.begin_at(arrival);
		std::vector<bool> is_reached(level.items.size());
		use_all(level, collision, walker, is_reached);
		const std::size_t first_count = walker.get_nodes().size();
		// now everything that the story could take away
		for (const world::Item& item : level.items)
		{
			// they come in the end
			if (item.type == "Platform")
			{
				collision.set_solid("item/" + item.id, true);
				walker.try_again_near(glm::vec3(item.transform[3]), 12.0f);
			}
			else if (item.type != "Container" && names.all.contains("item_" + item.id)) remove(collision, walker, "item/" + item.id, glm::vec3(item.transform[3]));
		}
		for (const world::Placement& placement : level.placements)
		{
			const std::string id = formats::to_lower(placement.name);
			if (!id.empty() && names.all.contains(id)) remove(collision, walker, "scenery/" + id, glm::vec3(placement.transform[3]));
		}
		std::vector<bool> is_reached_later = is_reached;
		use_all(level, collision, walker, is_reached_later);

		std::map<std::string, int> later;
		for (std::size_t i = 0; i < level.items.size(); i++)
		{
			const world::Item& item = level.items[i];
			if (!matters(item)) continue;
			if (is_reached_later[i])
			{
				if (!is_reached[i]) later[item.type]++;
				// a lock that nobody can open
				const bool has_key = !item.key.empty() && std::ranges::any_of(known_items, [&](const auto& known) { return known.second.key == item.key && known.first != item.id; });
				if (item.is_locked && item.lock_level == 0 && !has_key && !names.all.contains("item_" + item.id)) std::println("  LOCKED {} {}", item.type, describe(item.name, glm::vec3(item.transform[3])));
				continue;
			}
			std::println("  ITEM {} {}{}{}", item.type, describe(item.name, glm::vec3(item.transform[3])), game.is_item_visible(item) ? "" : " (hidden)", names.all.contains("item_" + item.id) ? " (story)" : "");
		}
		for (const world::Character& character : level.characters)
		{
			if (character.dialog.empty() || character.flies || walker.find_near(character.position, reach, 2.5f)) continue;
			std::println("  PERSON {}", describe(character.name, character.position));
		}
		for (const std::string& area_name : names.player_areas)
		{
			const auto area = triggers.areas.find(area_name);
			if (area == triggers.areas.end() || formats::to_lower(area->second.level_directory) != lower_name) continue;
			if (std::ranges::any_of(walker.get_nodes(), [&](const glm::vec3& node) { return area->second.contains(node) || area->second.contains(node + glm::vec3(0.0f, 0.0f, 1.0f)); })) continue;
			glm::vec2 middle(0.0f);
			for (const glm::vec2& corner : area->second.corners) middle += corner / float(area->second.corners.size());
			std::println("  AREA {}", describe(area_name, glm::vec3(middle, area->second.bottom)));
		}
		// where the ways end that would lead there
		std::vector<glm::vec3> lost;
		for (std::size_t i = 0; i < level.items.size(); i++)
		{
			if (matters(level.items[i]) && !is_reached_later[i]) lost.push_back(glm::vec3(level.items[i].transform[3]));
		}
		for (int group = 1; walker.get_nodes().size() < max_explained_count && group <= 6 && !lost.empty(); group++)
		{
			Walker other(collision, places, jumps_high);
			other.begin_at(lost.front() + glm::vec3(0.0f, 0.0f, 0.3f));
			for (const float angle : {0.0f, 1.5f, 3.0f, 4.5f}) other.begin_at(lost.front() + glm::vec3(std::sin(angle), std::cos(angle), 0.5f));
			other.walk();
			const std::size_t size = lost.size();
			const glm::vec3 first = lost.front();
			std::erase_if(lost, [&](const glm::vec3& place) { return place == first || other.find_near(place, reach, 3.0f); });
			if (other.get_nodes().empty()) continue;
			std::pair<glm::vec3, glm::vec3> gap;
			float distance = 40.0f;
			for (const glm::vec3& node : other.get_nodes())
			{
				if (const auto near = walker.find_near(node, 4.0f, 4.0f); near && glm::distance(*near, node) < distance)
				{
					distance = glm::distance(*near, node);
					gap = {*near, node};
				}
			}
			if (distance == 40.0f)
			{
				for (std::size_t i = 0; i < other.get_nodes().size(); i += 1 + other.get_nodes().size() / 2000)
				{
					for (std::size_t j = 0; j < walker.get_nodes().size(); j += 1 + walker.get_nodes().size() / 5000)
					{
						if (const float length = glm::distance(other.get_nodes()[i], walker.get_nodes()[j]); length < distance)
						{
							distance = length;
							gap = {walker.get_nodes()[j], other.get_nodes()[i]};
						}
					}
				}
			}
			std::println("  GAP of {:.1f} m before {} things and {} places around {}: from {}, {}", distance, size - lost.size(), other.get_nodes().size(), describe("", first), describe("", gap.first), describe("", gap.second));
			const glm::vec3 middle = (gap.first + gap.second) / 2.0f;
			if (distance > 0.1f && distance < 1.5f) tell_obstacles(level, geometry, middle);
			for (const world::Item& item : level.items)
			{
				if (glm::distance(glm::vec3(item.transform[3]), middle) < 5.0f && item.type != "Consumable") std::println("    {} {} {:.1f} m away{}", item.type, item.name, glm::distance(glm::vec3(item.transform[3]), middle), names.all.contains("item_" + item.id) ? " (story)" : "");
			}
		}
		std::string summary;
		for (const auto& [type, count] : later) summary += std::format(" {} x {}", count, type);
		std::println("  {:.0f} s, {} places from {} arrivals, {} with the story;{}", std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count(), first_count, arrivals.size(), walker.get_nodes().size(), summary.empty() ? " nothing waits for it" : " only then:" + summary);
	}

private:
	const formats::GameFiles& files;
	const formats::CharacterCatalog& catalog;
	world::Episode episode;
	world::Triggers triggers;
	world::MapData map_data;
	model::TextureCache textures;
	StoryNames names;
	std::unordered_map<std::string, world::ItemKind> known_items;
	// by the point where it leads to, the level that has the door
	std::unordered_map<std::string, std::string> entrances;

	static std::string describe(const std::string& name, glm::vec3 position) { return std::format("{} at {:.1f},{:.1f},{:.1f}", name, position.x, position.y, position.z); }
	static bool matters(const world::Item& item) { return item.can_pick_up || item.type == "Container" || item.type == "Door" || item.type == "Ladder" || (item.can_be_used && item.belongs_to_story); }
	static void remove(sim::Collision& collision, Walker& walker, const std::string& name, glm::vec3 position)
	{
		constexpr float distance = 12.0f;
		collision.set_solid(name, false);
		walker.try_again_near(position, distance);
	}

	// what is in the way there, if it was there at the beginning
	static void tell_obstacles(const world::Level& level, const sim::Geometry& geometry, glm::vec3 feet)
	{
		constexpr glm::vec3 low(-0.4f, -0.4f, 0.5f);
		constexpr glm::vec3 high(0.4f, 0.4f, 1.6f);
		for (const sim::SolidPlacement& placement : geometry.placements)
		{
			const sim::SolidMesh& mesh = geometry.meshes[placement.mesh];
			const auto get_corner = [&](std::size_t i) { return glm::vec3(placement.transform * glm::vec4(mesh.vertices[mesh.indices[i]], 1.0f)) - feet; };
			bool is_there = false;
			for (std::size_t i = 0; i + 2 < mesh.indices.size() && !is_there; i += 3)
			{
				const std::array corners{get_corner(i), get_corner(i + 1), get_corner(i + 2)};
				is_there = glm::all(glm::lessThan(glm::min(glm::min(corners[0], corners[1]), corners[2]), high)) && glm::all(glm::greaterThan(glm::max(glm::max(corners[0], corners[1]), corners[2]), low));
			}
			if (is_there) std::println("    in the way: {}{}", placement.is_barrier ? "a barrier" : placement.is_water ? "water" : placement.mesh < level.models.size() ? level.models[placement.mesh].nodes.front().name : "something", placement.name.empty() ? "" : " " + placement.name);
		}
	}

	// goes everywhere, and uses all doors, ladders and elevators on the way
	void use_all(const world::Level& level, sim::Collision& collision, Walker& walker, std::vector<bool>& is_reached) const
	{
		std::set<std::size_t> used_teleporters;
		for (bool has_changed = true; has_changed;)
		{
			has_changed = false;
			walker.walk();
			for (std::size_t i = 0; i < names.teleporters.size(); i++)
			{
				const auto& [area_name, point_name] = names.teleporters[i];
				const auto area = triggers.areas.find(area_name);
				const auto point = triggers.points.find(point_name);
				if (area == triggers.areas.end() || point == triggers.points.end() || used_teleporters.contains(i)) continue;
				if (formats::to_lower(area->second.level_directory) != formats::to_lower(level.name) || formats::to_lower(point->second.level_directory) != formats::to_lower(level.name)) continue;
				if (std::ranges::none_of(walker.get_nodes(), [&](const glm::vec3& node) { return area->second.contains(node + glm::vec3(0.0f, 0.0f, 0.5f)); })) continue;
				used_teleporters.insert(i);
				walker.begin_at(point->second.position);
				has_changed = true;
			}
			for (std::size_t i = 0; i < level.items.size(); i++)
			{
				const world::Item& item = level.items[i];
				if (is_reached[i]) continue;
				const glm::vec3 position(item.transform[3]);
				if (item.type == "Ladder" && level.item_models[i])
				{
					const model::Model& model = level.models[*level.item_models[i]];
					const model::Bounds bounds = model::find_bounds(model, model.place_nodes(model.get_poses()));
					const glm::vec2 middle = glm::vec2(bounds.min + bounds.max) / 2.0f;
					const glm::vec3 low(item.transform * glm::vec4(middle, bounds.min.z, 1.0f));
					const glm::vec3 high(item.transform * glm::vec4(middle, bounds.max.z, 1.0f));
					if (!walker.find_near(low, reach, 4.0f) && !walker.find_near(high, reach, 4.0f)) continue;
					for (int j = 0; j < 8; j++)
					{
						const float angle = float(j) * std::numbers::pi_v<float> / 4.0f;
						const glm::vec3 side(std::sin(angle), std::cos(angle), 1.0f);
						walker.begin_at(low + side);
						walker.begin_at(high + side);
					}
				}
				else if (!walker.find_near(position, reach, 3.0f)) continue;
				is_reached[i] = true;
				has_changed = true;
				if (item.type == "Door" && item.destination.empty()) remove(collision, walker, "item/" + item.id, position);
				if (!item.debris_file.empty()) remove(collision, walker, "item/" + item.id, position);
				std::vector<std::string> points;
				if (!item.destination.empty()) points.push_back(formats::to_lower(item.destination));
				if (const auto more = names.points_of_items.find(item.id); more != names.points_of_items.end()) points.append_range(more->second);
				for (const std::string& name : points)
				{
					const auto point = triggers.points.find(name);
					if (point != triggers.points.end() && formats::to_lower(point->second.level_directory) == formats::to_lower(level.name))
					{
						walker.begin_at(point->second.position);
						walker.begin_in_air(point->second.position);
					}
				}
			}
		}
	}
};
} // namespace

void find_ways(const formats::GameFiles& files, std::string_view text)
{
	const formats::CharacterCatalog catalog = model::load_character_catalog(files);
	// a whole name means only that level
	const bool is_level = std::ranges::contains(world::find_levels(files), text);
	for (const world::Episode episode : {world::Episode::EgoDraconis, world::Episode::FlamesOfVengeance})
	{
		std::optional<Surveyor> surveyor;
		for (const std::string& name : world::find_levels(files))
		{
			if (world::get_episode(name) != episode || !formats::to_lower(name).contains(formats::to_lower(text)) || (is_level && name != text)) continue;
			if (!surveyor) surveyor.emplace(files, catalog, episode);
			surveyor->survey(name);
		}
	}
}
