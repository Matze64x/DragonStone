// where players choose their hero before a new game, a part of GameView's interface
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "app/game_view.hpp"
#include "app/stage.hpp"
#include "formats/text.hpp"

namespace app
{
namespace
{
constexpr ImU32 bright_color = IM_COL32(255, 244, 214, 255);
constexpr ImU32 text_color = IM_COL32(222, 205, 170, 255);
constexpr ImU32 title_color = IM_COL32(255, 200, 110, 255);
constexpr ImU32 dark_color = IM_COL32(140, 130, 112, 255);

// The meshes for players among those of a directory. The first one is empty, for the usual one.
std::vector<std::string> find_meshes(const formats::GameFiles& files, std::string_view directory, std::string_view start)
{
	const std::string path = formats::to_lower(std::format("{}{}", directory, start));
	std::vector<std::string> meshes{std::string()};
	for (const formats::GameFiles::Entry& entry : files.get_entries())
	{
		if (!formats::normalize_path(entry.name).starts_with(path)) continue;
		const std::string_view name = std::string_view(entry.name).substr(directory.size());
		meshes.emplace_back(name.substr(0, name.rfind('.')));
	}
	std::ranges::sort(meshes);
	return meshes;
}

void draw_centered(ImDrawList& list, ImFont& font, float size, ImVec2 middle, ImU32 color, const std::string& text)
{
	const ImVec2 extent = font.CalcTextSizeA(size, 10000.0f, 0.0f, text.c_str());
	list.AddText(&font, size, ImVec2(middle.x - extent.x / 2.0f, middle.y - extent.y / 2.0f), color, text.c_str());
}
} // namespace

void GameView::begin_creation()
{
	constexpr std::string_view male = "Win32/Characters/HumanMale/Meshes/";
	constexpr std::string_view female = "Win32/Characters/HumanFemale/Meshes/";
	creation.emplace();
	creation->heads = {find_meshes(files, male, "Hero_M_Head_"), find_meshes(files, female, "Hero_F_Head_")};
	creation->hairs = {find_meshes(files, male, "Hero_M_Hair_"), find_meshes(files, female, "Hero_F_Hair_")};
	// beginning with how the hero looks now
	const rpg::Hero& hero = game->get_hero(own_player);
	creation->is_female = hero.is_female;
	const std::size_t kind = hero.is_female ? 1 : 0;
	const auto find = [](const std::vector<std::string>& all, const std::string& name) { const auto found = std::ranges::find(all, name); return found == all.end() ? 0 : std::size_t(found - all.begin()); };
	creation->head = find(creation->heads[kind], hero.head);
	creation->hair = find(creation->hairs[kind], hero.hair);
	if (episode == world::Episode::FlamesOfVengeance && game->get_creation() == game::Game::Creation::New) creation->presets = world::load_hero_presets(files);
}

void GameView::draw_creation()
{
	const GameUi& ui = context.ui;
	const Stage stage(ImGui::GetIO().DisplaySize, Stage::wide_width);
	const float scale = stage.scale;
	ImDrawList& list = *ImGui::GetBackgroundDrawList();
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	constexpr float left = 860.0f;
	constexpr float right = 1480.0f;
	constexpr float middle = (left + right) / 2.0f;
	constexpr float row_height = 92.0f;
	const float bottom = creation->presets.empty() ? 760.0f : 760.0f + row_height;
	list.AddRectFilled(stage.at(left, 230.0f), stage.at(right, bottom), IM_COL32(12, 12, 15, 225), 6.0f * scale);
	list.AddRect(stage.at(left, 230.0f), stage.at(right, bottom), IM_COL32(120, 100, 70, 255), 6.0f * scale, 0, 2.0f * scale);
	draw_centered(list, *ui.title, 46.0f * scale, stage.at(middle, 285.0f), title_color, "Your hero");

	const std::size_t kind = creation->is_female ? 1 : 0;
	bool has_changed = false;
	float y = 370.0f;
	const auto draw_button = [&](float x, float button_y, float half_width, const std::string& text, float size)
	{
		const ImVec2 place = stage.at(x, button_y);
		const bool is_over = std::abs(mouse.x - place.x) < half_width * scale && std::abs(mouse.y - place.y) < size * 0.6f * scale;
		draw_centered(list, *ui.title, size * scale, place, is_over ? bright_color : title_color, text);
		if (!is_over || !ImGui::IsMouseClicked(ImGuiMouseButton_Left)) return false;
		context.sounds.post("buttonPressed");
		return true;
	};
	// goes around in circles
	const auto draw_choice = [&](const char* title, const std::string& value, std::size_t& index, std::size_t count)
	{
		draw_centered(list, *ui.text, 24.0f * scale, stage.at(middle, y - 28.0f), dark_color, title);
		draw_centered(list, *ui.text, 32.0f * scale, stage.at(middle, y + 6.0f), text_color, value);
		std::size_t change = 0;
		if (draw_button(left + 90.0f, y + 4.0f, 40.0f, "<", 48.0f)) change = count - 1;
		if (draw_button(right - 90.0f, y + 4.0f, 40.0f, ">", 48.0f)) change = 1;
		y += row_height;
		if (change == 0) return;
		index = (index + change) % count;
		has_changed = true;
	};
	std::size_t gender = kind;
	draw_choice("Gender", creation->is_female ? "Woman" : "Man", gender, 2);
	if (gender != kind)
	{
		creation->is_female = gender == 1;
		creation->head = creation->hair = 0;
	}
	const std::vector<std::string>& heads = creation->heads[gender];
	const std::vector<std::string>& hairs = creation->hairs[gender];
	draw_choice("Face", std::format("{} of {}", creation->head + 1, heads.size()), creation->head, heads.size());
	draw_choice("Hair", std::format("{} of {}", creation->hair + 1, hairs.size()), creation->hair, hairs.size());
	if (!creation->presets.empty())
	{
		std::string name = creation->preset < creation->presets.size() ? creation->presets[creation->preset].name : "Your own";
		if (!name.empty()) name.front() = char(std::toupper(static_cast<unsigned char>(name.front())));
		draw_choice("Class", name, creation->preset, creation->presets.size() + 1);
	}
	if (has_changed) game->set_hero_look(creation->is_female, heads[creation->head], hairs[creation->hair]);
	if (!draw_button(middle, y + 20.0f, 150.0f, game->get_creation() == game::Game::Creation::New ? "Begin" : "Done", 48.0f)) return;
	if (creation->preset < creation->presets.size()) game->begin_as(creation->presets[creation->preset]);
	else if (!creation->presets.empty()) game->begin_experienced();
	creation.reset();
	game->end_creation();
}
} // namespace app
