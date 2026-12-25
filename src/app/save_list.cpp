#include "app/save_list.hpp"

#include <algorithm>
#include <cctype>
#include <exception>
#include <format>
#include <utility>

#include <SDL3/SDL.h>

#include "app/menu_screen.hpp"
#include "game/records.hpp"
#include "world/episode.hpp"

namespace app
{
namespace
{
constexpr std::size_t row_count = 9;
constexpr ImU32 text_color = IM_COL32(222, 205, 170, 255);
constexpr ImU32 selected_text_color = IM_COL32(255, 244, 214, 255);
constexpr ImU32 dim_color = IM_COL32(150, 140, 120, 255);
constexpr ImU32 panel_color = IM_COL32(0, 0, 0, 190);
constexpr ImU32 selection_color = IM_COL32(250, 150, 70, 70);

// "BrokenValley_2" becomes "Broken Valley 2", and "001_BattleTower_Beach" becomes "Battle Tower Beach"
std::string make_readable(std::string_view name)
{
	// the original's own name for it is of no use to players
	if (name == "DZ1") return "Orobas Fjords";
	// what only sorts the files
	if (const std::size_t end = name.find('_'); end != std::string_view::npos && end + 1 < name.size())
	{
		const std::string_view prefix = name.substr(0, end);
		if (prefix == "Exp" || prefix == "DZ" || std::ranges::all_of(prefix, [](char letter) { return letter >= '0' && letter <= '9'; })) name.remove_prefix(end + 1);
	}
	std::string text;
	for (const char letter : name)
	{
		const bool begins_word = !text.empty() && text.back() != ' ' && (letter == '_' || (std::isupper(static_cast<unsigned char>(letter)) != 0 && std::islower(static_cast<unsigned char>(text.back())) != 0));
		if (begins_word) text += ' ';
		if (letter != '_') text += letter;
	}
	return text;
}

std::string describe_time(const std::filesystem::path& path)
{
	SDL_PathInfo info{};
	SDL_DateTime time{};
	const std::u8string file = path.u8string();
	if (!SDL_GetPathInfo(reinterpret_cast<const char*>(file.c_str()), &info) || !SDL_TimeToDateTime(info.modify_time, &time, true)) return {};
	return std::format("{}-{:02}-{:02}  {:02}:{:02}", time.year, time.month, time.day, time.hour, time.minute);
}
} // namespace

std::string describe_place(const std::string& level_directory)
{
	const world::LevelName place = world::split_level(level_directory);
	return make_readable(place.part == "Main" ? place.region : place.part);
}

void SaveList::open()
{
	entries.clear();
	for (std::filesystem::path& path : context.saves.find_all()) entries.push_back({.path = std::move(path), .time = {}, .text = {}});
	selected = 0;
	first = 0;
	shown.reset();
	if (!entries.empty()) read(entries.front());
}

void SaveList::read(Entry& entry)
{
	if (std::exchange(entry.is_read, true)) return;
	entry.time = describe_time(entry.path);
	const std::string name = entry.path.stem().string();
	const std::string kind = name.starts_with("auto") ? "Automatic" : name.starts_with("quick") ? "Quick save" : "";
	try
	{
		const game::SaveData data = game::read_save(read_file(entry.path));
		const world::LevelName place = world::split_level(data.place.level_directory);
		entry.text = std::format("Level {}, {}", data.heroes.front().level, make_readable(place.region));
		if (data.is_only_hero) entry.text = std::format("Level {}, only the hero", data.heroes.front().level);
		else if (place.part != "Main") entry.text += ", " + make_readable(place.part);
		entry.is_valid = true;
	}
	catch (const std::exception&)
	{
		entry.text = "Can't be loaded";
	}
	if (!kind.empty()) entry.text += " (" + kind + ")";
}

void SaveList::update()
{
	const std::filesystem::path* const path = get_selected();
	if (!path || (shown && shown->path == *path)) return;
	shown = Shown{.path = *path};
	const std::optional<SaveStore::Picture> picture = context.saves.read_picture(*path);
	if (!picture) return;
	std::vector<std::byte> pixels;
	pixels.reserve(picture->pixels.size() / 3 * 4);
	for (std::size_t i = 0; i < picture->pixels.size(); i++)
	{
		pixels.push_back(std::byte(picture->pixels[i]));
		if (i % 3 == 2) pixels.push_back(std::byte(0xff));
	}
	shown->id = context.renderer.show_moving_picture(picture->width, picture->height, pixels);
	shown->width = float(picture->width);
	shown->height = float(picture->height);
}

void SaveList::select(std::size_t next)
{
	if (next == selected || next >= entries.size()) return;
	selected = next;
	first = std::clamp(first, selected >= row_count ? selected - row_count + 1 : 0, selected);
	context.sounds.post("buttonRollOver");
}

bool SaveList::draw(float right, float scale, bool has_input)
{
	constexpr float picture_height = 340.0f;
	constexpr float row_height = 46.0f;
	constexpr float text_size = 30.0f;
	constexpr float margin = 20.0f;
	constexpr float top = 190.0f;
	const ImVec2 start(70.0f * scale, top * scale);
	const ImVec2 end(std::max(right, start.x + 300.0f * scale), start.y + (picture_height + row_height * float(row_count) + 3.0f * margin) * scale);
	ImDrawList& list = *ImGui::GetBackgroundDrawList();
	ImFont* const font = context.ui.text;
	list.AddRectFilled(start, end, panel_color, 8.0f * scale);
	const auto draw_centered = [&](const char* text, float y)
	{
		const float width = font->CalcTextSizeA(text_size * scale, end.x, 0.0f, text).x;
		list.AddText(font, text_size * scale, ImVec2((start.x + end.x - width) / 2.0f, y), dim_color, text);
	};
	const float middle = start.y + (margin + (picture_height - text_size) / 2.0f) * scale;
	if (entries.empty())
	{
		draw_centered("There are no saved games.", middle);
		return false;
	}

	if (shown && shown->id != 0)
	{
		const float size = std::min(picture_height * scale / shown->height, (end.x - start.x - 2.0f * margin * scale) / shown->width);
		const ImVec2 extent(shown->width * size, shown->height * size);
		const ImVec2 corner((start.x + end.x - extent.x) / 2.0f, start.y + (margin * scale) + (picture_height * scale - extent.y) / 2.0f);
		list.AddImage(ImTextureID(shown->id), corner, ImVec2(corner.x + extent.x, corner.y + extent.y));
		list.AddRect(corner, ImVec2(corner.x + extent.x, corner.y + extent.y), dim_color);
	}
	else draw_centered("No picture", middle);

	const ImGuiIO& io = ImGui::GetIO();
	if (has_input)
	{
		if (ImGui::IsKeyPressed(ImGuiKey_RightArrow) || ImGui::IsKeyPressed(ImGuiKey_PageDown)) select(selected + 1);
		if ((ImGui::IsKeyPressed(ImGuiKey_LeftArrow) || ImGui::IsKeyPressed(ImGuiKey_PageUp)) && selected > 0) select(selected - 1);
		if (entries.size() > row_count && io.MouseWheel != 0.0f) first = std::size_t(std::clamp(std::ptrdiff_t(first) - std::ptrdiff_t(io.MouseWheel > 0.0f ? 1 : -1), std::ptrdiff_t(0), std::ptrdiff_t(entries.size() - row_count)));
	}
	bool is_chosen = false;
	const float rows_start = start.y + (picture_height + 2.0f * margin) * scale;
	for (std::size_t i = first; i < std::min(first + row_count, entries.size()); i++)
	{
		Entry& entry = entries[i];
		read(entry);
		const ImVec2 row_start(start.x + margin * scale, rows_start + row_height * scale * float(i - first));
		const ImVec2 row_end(end.x - margin * scale, row_start.y + row_height * scale);
		const bool is_hovered = has_input && io.MousePos.x >= row_start.x && io.MousePos.x < row_end.x && io.MousePos.y >= row_start.y && io.MousePos.y < row_end.y;
		if (is_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
		{
			is_chosen = i == selected && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
			select(i);
		}
		if (i == selected) list.AddRectFilled(row_start, row_end, selection_color, 4.0f * scale);
		else if (is_hovered) list.AddRect(row_start, row_end, selection_color, 4.0f * scale);
		const ImU32 color = !entry.is_valid ? dim_color : i == selected ? selected_text_color : text_color;
		const float y = row_start.y + (row_height - text_size) / 2.0f * scale;
		const ImVec4 clip(row_start.x, row_start.y, row_end.x, row_end.y);
		list.AddText(font, text_size * scale, ImVec2(row_start.x + 10.0f * scale, y), color, entry.time.c_str(), nullptr, 0.0f, &clip);
		list.AddText(font, text_size * scale, ImVec2(row_start.x + 290.0f * scale, y), color, entry.text.c_str(), nullptr, 0.0f, &clip);
	}
	// where one is in a long list
	if (entries.size() > row_count)
	{
		const float height = row_height * scale * float(row_count);
		const float x = end.x - margin * 0.6f * scale;
		const float bar_start = rows_start + height * float(first) / float(entries.size());
		list.AddRectFilled(ImVec2(x, bar_start), ImVec2(x + 6.0f * scale, bar_start + height * float(row_count) / float(entries.size())), dim_color, 3.0f * scale);
	}
	return is_chosen;
}
} // namespace app
