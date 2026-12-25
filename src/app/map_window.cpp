#include "app/game_view.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "app/stage.hpp"
#include "formats/text.hpp"
#include "world/episode.hpp"

namespace app
{
namespace
{
constexpr ImU32 text_color = IM_COL32(222, 205, 170, 255);
constexpr ImU32 bright_color = IM_COL32(255, 244, 214, 255);
constexpr ImU32 title_color = IM_COL32(255, 200, 110, 255);
constexpr ImU32 dark_color = IM_COL32(150, 140, 120, 255);

const std::string picture_start = "Map_Icon_";

struct Kind
{
	const char* name;
	const char* title;
};

// in the order of the legend
constexpr std::array<Kind, 6> kinds{{{"Quest_A", "Main quest"}, {"Objective", "Quests"}, {"ImportantNPC", "People"}, {"WaypointShrine", "Waypoint shrines"}, {"Entrance", "Entrances"}, {"AntiDragon", "Anti-dragon zones"}}};
} // namespace

void GameView::draw_marker(ImDrawList& list, const std::string& kind, ImVec2 middle, float size, ImU32 color)
{
	const uint64_t picture = find_icon(picture_start + kind);
	if (picture != 0) list.AddImage(ImTextureID(picture), ImVec2(middle.x - size / 2.0f, middle.y - size / 2.0f), ImVec2(middle.x + size / 2.0f, middle.y + size / 2.0f), ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), color);
}

void GameView::draw_map_picture(ImDrawList& list, const world::Map& map, ImVec2 origin, float size, ImVec2 start, ImVec2 end)
{
	const auto draw = [&](const std::string& name, ImVec2 from, float extent)
	{
		if (const uint64_t picture = find_icon(name); picture != 0) list.AddImage(ImTextureID(picture), from, ImVec2(from.x + extent, from.y + extent));
	};
	map_parts.insert(map.name + "_512");
	draw(map.name + "_512", origin, size);
	if (map.part_count < 2) return;
	const float extent = size / float(map.part_count);
	for (int row = 0; row < map.part_count; row++)
	{
		for (int column = 0; column < map.part_count; column++)
		{
			const ImVec2 from(origin.x + float(column) * extent, origin.y + float(row) * extent);
			const bool is_seen = from.x < end.x && from.y < end.y && from.x + extent > start.x && from.y + extent > start.y;
			if (!is_seen) continue;
			const std::string name = map.get_part_name(row, column);
			map_parts.insert(name);
			draw(name, from, extent);
		}
	}
}

void GameView::draw_map()
{
	constexpr float icon_size = 58.0f;
	constexpr float row_height = 46.0f;
	constexpr float max_scale = 2.0f;
	constexpr float picture_size = 512.0f;
	const GameUi& ui = context.ui;
	const Stage stage(ImGui::GetIO().DisplaySize, Stage::wide_width);
	const float scale = stage.scale;
	ImDrawList& list = *ImGui::GetBackgroundDrawList();
	const ImVec2 start = stage.at(511.0f, 94.0f);
	const ImVec2 end = stage.at(1540.0f, 1126.0f);
	list.AddRectFilled(stage.at(56.0f, 88.0f), stage.at(1545.0f, 1130.0f), IM_COL32(16, 14, 12, 245));

	// a house without a map of its own is somewhere on that of its region
	const std::string& level = scene.get_level().name;
	const world::MapData& data = game->get_map_data();
	const std::string region_level = world::make_level_directory(world::split_level(level).region, "Main");
	const world::Map* map = data.find_map(level);
	const bool is_here = map != nullptr;
	const std::string shown_level = formats::to_lower(is_here ? level : region_level);
	if (!map) map = data.find_map(region_level);
	const sim::PlayerState& player = game->get_simulation()->get_player(own_player);

	const float view_width = end.x - start.x;
	const float view_height = end.y - start.y;
	if (map)
	{
		// so many pixels of the map are one of the stage
		const float full_size = picture_size * float(map->part_count);
		const float min_zoom = std::min(view_width, view_height) / scale / full_size;
		if (map_view.level != shown_level)
		{
			map_view = {.level = shown_level, .middle = is_here ? map->find_place(glm::vec2(player.position)) : glm::vec2(0.5f), .zoom = std::max(min_zoom, 0.6f)};
			// the pictures of the last one aren't needed anymore
			forget_map_pictures();
		}
		const ImVec2 mouse = ImGui::GetIO().MousePos;
		const bool is_hovered = is_mouse_in(start, end);
		const auto get_origin = [&](float size) { return ImVec2(start.x + view_width / 2.0f - map_view.middle.x * size, start.y + view_height / 2.0f - map_view.middle.y * size); };
		if (const float wheel = ImGui::GetIO().MouseWheel; is_hovered && wheel != 0.0f)
		{
			// what is below the mouse stays there
			const float old_size = full_size * map_view.zoom * scale;
			map_view.zoom = std::clamp(map_view.zoom * std::pow(1.25f, wheel), min_zoom, std::max(max_scale, min_zoom));
			const float new_size = full_size * map_view.zoom * scale;
			const glm::vec2 offset(mouse.x - start.x - view_width / 2.0f, mouse.y - start.y - view_height / 2.0f);
			map_view.middle += offset / old_size - offset / new_size;
		}
		const float size = full_size * map_view.zoom * scale;
		if (is_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) map_view.is_dragged = true;
		if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) map_view.is_dragged = false;
		if (map_view.is_dragged) map_view.middle -= glm::vec2(ImGui::GetIO().MouseDelta.x, ImGui::GetIO().MouseDelta.y) / size;
		const auto limit = [&](float middle, float extent) { return size <= extent ? 0.5f : std::clamp(middle, extent / size / 2.0f, 1.0f - extent / size / 2.0f); };
		map_view.middle = glm::vec2(limit(map_view.middle.x, view_width), limit(map_view.middle.y, view_height));
		const ImVec2 origin = get_origin(size);
		const auto place = [&](glm::vec2 position)
		{
			const glm::vec2 found = map->find_place(position);
			return ImVec2(origin.x + found.x * size, origin.y + found.y * size);
		};
		list.PushClipRect(start, end, true);
		draw_map_picture(list, *map, origin, size, start, end);
		const world::Marker* hovered = nullptr;
		for (const world::Marker& marker : data.markers)
		{
			if (!game->is_marker_known(marker) || formats::to_lower(marker.level_directory) != shown_level) continue;
			const ImVec2 middle = place(marker.position);
			if (is_hovered && std::hypot(mouse.x - middle.x, mouse.y - middle.y) < icon_size * 0.4f * scale) hovered = &marker;
			draw_marker(list, marker.kind, middle, icon_size * scale);
		}
		if (is_here)
		{
			// it points to where the player looks
			const ImVec2 middle = place(glm::vec2(player.position));
			glm::vec2 up = map->turn(glm::vec2(std::sin(player.yaw), std::cos(player.yaw)));
			up *= icon_size * 0.85f * scale / std::max(glm::length(up), 1e-9f);
			const glm::vec2 right(-up.y, up.x);
			const auto corner = [&](float x, float y) { return ImVec2(middle.x + right.x * x + up.x * y, middle.y + right.y * x + up.y * y); };
			if (const uint64_t picture = find_icon(picture_start + "Player"); picture != 0) list.AddImageQuad(ImTextureID(picture), corner(-1.0f, 1.0f), corner(1.0f, 1.0f), corner(1.0f, -1.0f), corner(-1.0f, -1.0f));
		}
		if (hovered)
		{
			const ImVec2 middle = place(hovered->position);
			const ImVec2 extent = ui.text->CalcTextSizeA(30.0f * scale, 100000.0f, 0.0f, hovered->title.c_str());
			const float y = middle.y - icon_size * 0.75f * scale;
			const float x = std::clamp(middle.x, start.x + extent.x / 2.0f + 12.0f * scale, end.x - extent.x / 2.0f - 12.0f * scale);
			list.AddRectFilled(ImVec2(x - extent.x / 2.0f - 10.0f * scale, y - 20.0f * scale), ImVec2(x + extent.x / 2.0f + 10.0f * scale, y + 20.0f * scale), IM_COL32(0, 0, 0, 200), 6.0f * scale);
			draw_line(list, *ui.text, 30.0f * scale, ImVec2(x, y), bright_color, hovered->title, Alignment::Middle);
		}
		list.PopClipRect();
	}
	else draw_line(list, *ui.text, 34.0f * scale, ImVec2((start.x + end.x) / 2.0f, (start.y + end.y) / 2.0f), dark_color, "Nobody has drawn a map of this place.", Alignment::Middle);
	GameUi::draw(list, ui.find("mainMap_I33"), stage.at(-69.0f, 22.0f), scale);

	// what is known, by its kind
	float y = 140.0f;
	constexpr float bottom = 1060.0f;
	for (const Kind& kind : kinds)
	{
		bool is_first = true;
		for (const world::Marker& marker : data.markers)
		{
			if (!map || marker.kind != kind.name || !game->is_marker_known(marker) || formats::to_lower(marker.level_directory) != shown_level) continue;
			if (y + row_height * (is_first ? 2.0f : 1.0f) > bottom) break;
			// these all have the same name
			if (!is_first && kind.name == std::string_view("AntiDragon")) break;
			if (std::exchange(is_first, false))
			{
				draw_marker(list, kind.name, stage.at(100.0f, y + row_height / 2.0f), 50.0f * scale);
				draw_line(list, *ui.title, 32.0f * scale, stage.at(135.0f, y + row_height / 2.0f), title_color, kind.title);
				y += row_height;
			}
			const ImVec2 row_start = stage.at(76.0f, y);
			const ImVec2 row_end = stage.at(472.0f, y + row_height);
			const bool is_hovered = is_mouse_in(row_start, row_end);
			if (is_hovered) list.AddRectFilled(row_start, row_end, IM_COL32(250, 150, 70, 30), 4.0f * scale);
			draw_line(list, *ui.text, 29.0f * scale, stage.at(135.0f, y + row_height / 2.0f), is_hovered ? bright_color : text_color, marker.title, Alignment::Left, 330.0f * scale);
			if (is_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
			{
				map_view.middle = map->find_place(marker.position);
				context.sounds.post("slotPressed");
			}
			y += row_height;
		}
		if (!is_first) y += 14.0f;
	}
	draw_line(list, *ui.text, 25.0f * scale, stage.at(276.0f, 1088.0f), dark_color, "Drag the map, zoom with the wheel", Alignment::Middle, 380.0f * scale);
}

void GameView::draw_shrine()
{
	using Kind = game::PlayerInput::Command::Kind;
	constexpr ImVec2 corner(410.5f, 244.0f);
	constexpr float middle = corner.x + 388.0f;
	constexpr float list_x = corner.x + 132.0f;
	constexpr float list_y = corner.y + 246.0f;
	constexpr float row_width = 516.0f;
	constexpr float row_height = 58.0f;
	constexpr std::size_t row_count = 7;
	const GameUi& ui = context.ui;
	const Stage stage(ImGui::GetIO().DisplaySize);
	const float scale = stage.scale;
	ImDrawList& list = *ImGui::GetBackgroundDrawList();
	GameUi::draw(list, ui.find("bt_disenchant_I1C"), stage.at(corner.x, corner.y), scale);
	draw_line(list, *ui.title, 30.0f * scale, stage.at(middle, corner.y + 126.0f), title_color, "Waypoint shrine", Alignment::Middle, 230.0f * scale);
	draw_line(list, *ui.text, 32.0f * scale, stage.at(middle, corner.y + 192.0f), bright_color, game->get_open_shrine(own_player)->title, Alignment::Middle, 470.0f * scale);
	const std::vector<const world::Shrine*> destinations = game->get_destinations(own_player);
	const std::size_t last_first = destinations.size() > row_count ? destinations.size() - row_count : 0;
	if (const float wheel = ImGui::GetIO().MouseWheel; wheel != 0.0f) first_shrine = wheel < 0.0f ? first_shrine + 1 : first_shrine - std::min<std::size_t>(first_shrine, 1);
	first_shrine = std::min(first_shrine, last_first);
	for (std::size_t i = first_shrine; i < std::min(first_shrine + row_count, destinations.size()); i++)
	{
		const float y = list_y + row_height * float(i - first_shrine);
		const bool is_hovered = is_mouse_in(stage.at(list_x, y), stage.at(list_x + row_width, y + row_height));
		if (is_hovered) list.AddRectFilled(stage.at(list_x, y), stage.at(list_x + row_width, y + row_height), IM_COL32(250, 150, 70, 35), 4.0f * scale);
		draw_line(list, *ui.text, 31.0f * scale, stage.at(list_x + 18.0f, y + row_height / 2.0f), is_hovered ? bright_color : text_color, destinations[i]->title, Alignment::Left, (row_width - 36.0f) * scale);
		if (i + 1 < destinations.size()) GameUi::draw(list, ui.find("bt_alchemistGarden_I5"), stage.at(list_x, y + row_height - 26.0f), scale);
		if (!is_hovered || !ImGui::IsMouseClicked(ImGuiMouseButton_Left)) continue;
		input.command = {.kind = Kind::Travel, .number = uint32_t(i), .slot = {}};
		context.sounds.post("buttonPressed");
	}
	const GameUi::Picture& cross = ui.find("battleTower_main_IC");
	constexpr float cross_scale = 0.55f;
	const ImVec2 start = stage.at(corner.x + 646.0f, corner.y + 139.0f);
	const ImVec2 end(start.x + cross.width * cross_scale * scale, start.y + cross.height * cross_scale * scale);
	GameUi::draw(list, cross, start, cross_scale * scale);
	if (is_mouse_in(start, end) && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) input.command = {.kind = Kind::CloseShrine, .number = 0, .slot = {}};
}

void GameView::forget_map_pictures()
{
	std::vector<uint64_t> ids;
	std::erase_if(icons, [&](const auto& icon)
	{
		const bool is_map = map_parts.contains(icon.first);
		if (is_map && icon.second != 0) ids.push_back(icon.second);
		return is_map;
	});
	map_parts.clear();
	old_pictures.insert(old_pictures.end(), ids.begin(), ids.end());
}

void GameView::draw_window_tabs()
{
	constexpr std::array<std::pair<Window, const char*>, 4> tabs{{{Window::Inventory, "Inventory"}, {Window::Skills, "Skills"}, {Window::Map, "Map"}, {Window::Quests, "Quests"}}};
	constexpr float tab_width = 168.0f;
	constexpr float top = 7.0f;
	constexpr float height = 58.0f;
	const GameUi& ui = context.ui;
	const Stage stage(ImGui::GetIO().DisplaySize, Stage::wide_width);
	const float scale = stage.scale;
	ImDrawList& list = *ImGui::GetForegroundDrawList();
	GameUi::draw(list, ui.find("menuOverview_ID"), stage.at(188.6f, 0.75f), scale);
	const float first = Stage::width / 2.0f - tab_width * float(tabs.size()) / 2.0f;
	for (std::size_t i = 0; i < tabs.size(); i++)
	{
		const float x = first + tab_width * float(i);
		const bool is_open = window == tabs[i].first;
		const bool is_hovered = is_mouse_in(stage.at(x, top), stage.at(x + tab_width, top + height));
		GameUi::draw(list, ui.find("characterCreation_I75"), stage.at(x, top), scale, is_open || is_hovered ? IM_COL32_WHITE : IM_COL32(150, 150, 150, 255));
		if (is_open) list.AddRectFilled(stage.at(x + 8.0f, top + height - 5.0f), stage.at(x + tab_width - 8.0f, top + height - 2.0f), title_color, 2.0f * scale);
		draw_line(list, *ui.text, 29.0f * scale, stage.at(x + tab_width / 2.0f, top + 28.0f), is_open ? title_color : is_hovered ? bright_color : text_color, tabs[i].second, Alignment::Middle, (tab_width - 24.0f) * scale);
		if (is_hovered && !is_open && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) open_window(tabs[i].first);
	}
	const GameUi::Picture& cross = ui.find("battleTower_main_IC");
	constexpr float cross_scale = 0.55f;
	const ImVec2 cross_start = stage.at(1316.0f, 31.0f);
	const ImVec2 cross_end(cross_start.x + cross.width * cross_scale * scale, cross_start.y + cross.height * cross_scale * scale);
	const bool is_hovered = is_mouse_in(cross_start, cross_end);
	GameUi::draw(list, cross, cross_start, cross_scale * scale, is_hovered ? IM_COL32_WHITE : IM_COL32(190, 190, 190, 255));
	if (is_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) open_window(Window::None);
}

void GameView::open_window(Window next)
{
	if (next != Window::None) context.sounds.post(window == Window::None ? "openMenu" : "buttonPressed");
	window = next;
	book.reset();
}
} // namespace app
