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

void draw_centered(ImDrawList& list, ImFont& font, float size, ImVec2 middle, ImU32 color, const std::string& text)
{
	const ImVec2 extent = font.CalcTextSizeA(size, 10000.0f, 0.0f, text.c_str());
	list.AddText(&font, size, ImVec2(middle.x - extent.x / 2.0f, middle.y - extent.y / 2.0f), color, text.c_str());
}
} // namespace

void GameView::begin_creation()
{
	creation.emplace();
	creation->looks = world::load_hero_looks(files);
	// beginning with how the hero looks now
	const rpg::Hero& hero = game->get_hero(own_player);
	creation->is_female = hero.is_female;
	const world::HeroLooks& looks = creation->looks[hero.is_female ? 1 : 0];
	const auto find = [](const std::vector<world::HeroLooks::Choice>& all, const std::string& name) { const auto found = std::ranges::find(all, name, &world::HeroLooks::Choice::name); return found == all.end() ? 0 : std::size_t(found - all.begin()); };
	creation->head = find(looks.faces, hero.head);
	creation->voice = find(looks.voices, hero.voice);
	for (std::size_t i = 0; i < looks.hairs.size(); i++)
	{
		if (!std::ranges::contains(looks.hairs[i].colors, hero.hair, &world::HeroLooks::Choice::name)) continue;
		creation->hair = i;
		creation->hair_color = find(looks.hairs[i].colors, hero.hair);
	}
	context.sounds.load_bank("TestVoices");
	if (hero.head.empty()) choose_look();
	if (episode == world::Episode::FlamesOfVengeance && game->get_creation() == game::Game::Creation::New) creation->presets = world::load_hero_presets(files);
}

void GameView::choose_look()
{
	const world::HeroLooks& looks = creation->looks[creation->is_female ? 1 : 0];
	const auto get_name = [](const std::vector<world::HeroLooks::Choice>& all, std::size_t index) { return index < all.size() ? all[index].name : std::string(); };
	const game::HeroLook look{creation->is_female, get_name(looks.faces, creation->head), creation->hair < looks.hairs.size() ? get_name(looks.hairs[creation->hair].colors, creation->hair_color) : std::string(), get_name(looks.voices, creation->voice)};
	// all games of those who play together have to change in the same tick
	if (chooses_own_look) input.look = look;
	else game->set_hero_look(look);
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
	const float bottom = creation->presets.empty() ? 944.0f : 944.0f + row_height;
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
		if (change == 0 || count == 0) return;
		index = (index + change) % count;
		has_changed = true;
	};
	std::size_t gender = kind;
	draw_choice("Gender", creation->is_female ? "Woman" : "Man", gender, 2);
	if (gender != kind)
	{
		creation->is_female = gender == 1;
		creation->head = creation->hair = creation->hair_color = creation->voice = 0;
	}
	const world::HeroLooks& looks = creation->looks[gender];
	const auto get_title = [](const std::vector<world::HeroLooks::Choice>& all, std::size_t index) { return index < all.size() ? all[index].title : std::string("-"); };
	draw_choice("Face", get_title(looks.faces, creation->head), creation->head, looks.faces.size());
	draw_choice("Hair", creation->hair < looks.hairs.size() ? looks.hairs[creation->hair].title : "-", creation->hair, looks.hairs.size());
	if (creation->hair < looks.hairs.size())
	{
		const std::vector<world::HeroLooks::Choice>& colors = looks.hairs[creation->hair].colors;
		// the same one with another style
		creation->hair_color = std::min(creation->hair_color, colors.size() - 1);
		draw_choice("Hair color", get_title(colors, creation->hair_color), creation->hair_color, colors.size());
	}
	const std::size_t last_voice = creation->voice;
	draw_choice("Voice", get_title(looks.voices, creation->voice), creation->voice, looks.voices.size());
	if (creation->voice != last_voice)
	{
		context.sounds.post("Stop_TestVoices");
		context.sounds.post(std::format("Test_{}{}", creation->is_female ? "Female" : "Male", creation->voice + 1));
	}
	if (!creation->presets.empty())
	{
		std::string name = creation->preset < creation->presets.size() ? creation->presets[creation->preset].name : "Your own";
		if (!name.empty()) name.front() = char(std::toupper(static_cast<unsigned char>(name.front())));
		draw_choice("Class", name, creation->preset, creation->presets.size() + 1);
	}
	if (has_changed) choose_look();
	if (!draw_button(middle, y + 20.0f, 150.0f, game->get_creation() == game::Game::Creation::New ? "Begin" : "Done", 48.0f)) return;
	if (creation->preset < creation->presets.size()) game->begin_as(creation->presets[creation->preset]);
	else if (!creation->presets.empty()) game->begin_experienced();
	context.sounds.unload_bank("TestVoices");
	if (chooses_own_look)
	{
		choose_look();
		chooses_own_look = false;
		creation.reset();
		return;
	}
	if (shared)
	{
		const rpg::Hero& hero = game->get_hero(own_player);
		input.look = game::HeroLook{.is_female = hero.is_female, .head = hero.head, .hair = hero.hair, .voice = hero.voice};
		has_chosen_look = true;
		creation.reset();
		return;
	}
	creation.reset();
	game->end_creation();
}
} // namespace app
