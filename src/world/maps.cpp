#include "world/maps.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <span>
#include <utility>

#include "formats/error.hpp"
#include "formats/initial_save.hpp"
#include "formats/text.hpp"
#include "formats/xml_document.hpp"
#include "world/triggers.hpp"

namespace world
{
namespace
{
std::string get_text(const formats::XmlElement& parent, std::string_view name)
{
	const std::optional<formats::XmlElement> child = parent.find_child(name);
	return child ? std::string(child->get_text()) : std::string();
}

// everything that looks like a number
std::vector<float> read_numbers(std::string_view text)
{
	constexpr std::string_view letters = "-.0123456789";
	std::vector<float> numbers;
	for (std::size_t start = text.find_first_of(letters); start != std::string_view::npos; start = text.find_first_of(letters, start))
	{
		const std::size_t end = std::min(text.find_first_not_of(letters, start), text.size());
		float number = 0.0f;
		if (std::from_chars(text.data() + start, text.data() + end, number).ec == std::errc()) numbers.push_back(number);
		start = end;
	}
	return numbers;
}

std::optional<Map> read_map(const formats::XmlElement& source)
{
	const std::vector<float> places = read_numbers(get_text(source, "DetailMapCoordinates"));
	// some of these have a comma instead of a point
	std::string text = get_text(source, "GameCoordinates");
	std::ranges::replace(text, ',', '.');
	const std::vector<float> positions = read_numbers(text);
	const std::vector<float> size = read_numbers(get_text(source, "Size"));
	const std::vector<float> part_count = read_numbers(get_text(source, "RegionMapMultiplier"));
	if (places.size() != 4 || positions.size() != 6 || size.size() != 1 || part_count.size() != 1) return std::nullopt;
	std::optional<Map> map = make_map(get_text(source, "MapName"), size[0], {{places[0], places[1]}, {places[2], places[3]}}, {{positions[0], positions[1]}, {positions[3], positions[4]}});
	// there are ten letters
	if (map) map->part_count = int(std::clamp(part_count[0], 1.0f, 10.0f));
	return map;
}

void load_markers(const formats::GameFiles& files, Episode episode, MapData& data)
{
	std::vector<Marker>& markers = data.markers;
	const std::string directory = get_episode_directory(episode);
	if (const formats::GameFiles::Entry* const entry = files.find("Win32/" + directory + "/Story/init_savegame.dsg"))
	{
		try
		{
			for (formats::MapMarker& source : formats::read_map_markers(formats::unpack_initial_save(files.read(*entry))))
			{
				markers.push_back({.name = formats::to_lower(source.name), .level_directory = make_level_directory(source.region, source.part), .position = glm::vec2(source.x, source.y), .kind = std::move(source.kind), .title = std::move(source.title), .belongs_to_story = source.belongs_to_story, .is_known = source.is_known});
			}
		}
		catch (const formats::FormatError&)
		{
			markers.clear();
		}
	}
	// the original adds those of the shrines when it finds them
	const formats::GameFiles::Entry* const entry = files.find(directory + "/waypoints.xml");
	if (!entry) return;
	const formats::XmlDocument document(files.read(*entry));
	const Triggers triggers = load_triggers(files, episode);
	const std::optional<formats::XmlElement> list = document.get_root().find_child("waypoints");
	if (!list) return;
	for (const formats::XmlElement source : list->get_children())
	{
		const auto point = triggers.points.find(formats::to_lower(source.find_attribute("DestinationTrigger").value_or("")));
		if (point == triggers.points.end()) continue;
		std::string name = formats::to_lower(std::format("WaypointMapmarker_{}", source.find_attribute("ItemUUID").value_or("")));
		std::erase_if(markers, [&](const Marker& marker) { return marker.name == name; });
		// the names all end with it
		std::string title(source.find_attribute("Name").value_or(""));
		constexpr std::string_view ending = " Waypoint";
		if (title.ends_with(ending)) title.resize(title.size() - ending.size());
		data.shrines.push_back({.item = formats::to_lower(source.find_attribute("ItemUUID").value_or("")), .title = title, .point = point->first, .marker = name});
		markers.push_back({.name = std::move(name), .level_directory = point->second.level_directory, .position = glm::vec2(point->second.position), .kind = "WaypointShrine", .title = std::move(title)});
	}
}
} // namespace

std::string Map::get_part_name(int row, int column) const
{
	return std::format("{}_{}_{}", name, char('A' + row), column);
}

const Map* MapData::find_map(std::string_view level_directory) const
{
	const auto map = maps.find(formats::to_lower(level_directory));
	return map == maps.end() ? nullptr : &map->second;
}

const Marker* MapData::find_marker(std::string_view name) const
{
	const std::string wanted = formats::to_lower(name);
	const auto marker = std::ranges::find(markers, wanted, &Marker::name);
	return marker == markers.end() ? nullptr : &*marker;
}

std::string get_marker_name(std::string_view door)
{
	return std::format("door/{}", formats::to_lower(door));
}

void MapData::add_entrances(std::span<const Entrance> entrances)
{
	constexpr float same_distance = 12.0f;
	constexpr const char* kind = "Entrance";
	const std::size_t count = markers.size();
	for (const Entrance& entrance : entrances)
	{
		if (!find_map(entrance.level_directory)) continue;
		const glm::vec2 position(entrance.position);
		const bool is_there = std::any_of(markers.begin(), markers.begin() + std::ptrdiff_t(count), [&](const Marker& marker) { return marker.kind == kind && glm::distance(marker.position, position) < same_distance && formats::to_lower(marker.level_directory) == formats::to_lower(entrance.level_directory); });
		if (!is_there) markers.push_back({.name = get_marker_name(entrance.door), .level_directory = entrance.level_directory, .position = position, .kind = kind, .title = entrance.title, .belongs_to_story = true});
	}
}

std::optional<Map> make_map(std::string name, float size, const glm::vec2 (&places)[2], const glm::vec2 (&positions)[2])
{
	constexpr float min_distance = 0.01f;
	const glm::vec2 drawn = (places[1] - places[0]) / size;
	const glm::vec2 real = positions[1] - positions[0];
	const float square = glm::dot(real, real);
	if (name.empty() || !(size > 0.0f) || !(square > min_distance)) return std::nullopt;
	// it is only turned and scaled, and down on the map is up in the level
	Map map{.name = std::move(name), .east = glm::vec2(drawn.x * real.x - drawn.y * real.y, drawn.x * real.y + drawn.y * real.x) / square};
	map.origin = places[0] / size - map.turn(positions[0]);
	return map;
}

MapData load_map_data(const formats::GameFiles& files, Episode episode)
{
	MapData data;
	load_markers(files, episode, data);
	const formats::GameFiles::Entry* const entry = files.find(get_episode_directory(episode) + "/coordinates.xml");
	if (!entry) return data;
	const formats::XmlDocument document(files.read(*entry));
	const std::optional<formats::XmlElement> list = document.get_root().find_child("MapCoordinates");
	if (!list) return data;
	for (const formats::XmlElement source : list->get_children())
	{
		const std::string part = get_text(source, "SubRegionName");
		std::optional<Map> map = read_map(source);
		if (map) data.maps.try_emplace(formats::to_lower(make_level_directory(get_text(source, "RegionName"), part.empty() ? "Main" : part)), std::move(*map));
	}
	return data;
}
} // namespace world
