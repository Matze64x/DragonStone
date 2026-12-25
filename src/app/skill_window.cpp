// the skills in the interface of GameView: the window where they are learned, and the bar with those in use
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <format>
#include <numbers>
#include <system_error>
#include <utility>

#include "app/game_view.hpp"
#include "formats/text.hpp"

namespace app
{
namespace
{
constexpr ImU32 bright_color = IM_COL32(255, 244, 214, 255);
constexpr ImU32 text_color = IM_COL32(222, 205, 170, 255);
constexpr ImU32 title_color = IM_COL32(255, 200, 110, 255);
constexpr ImU32 dark_color = IM_COL32(140, 130, 112, 255);
constexpr ImU32 bad_color = IM_COL32(225, 105, 80, 255);

// the original's stage
constexpr float stage_width = 1600.0f;
constexpr float stage_height = 1200.0f;
constexpr int column_count = 10;
constexpr int row_count = 6;
constexpr std::array<const char*, column_count> schools{"Necromancy", "Spirits", "Wizardry", "Battle magic", "Warrior", "Slayer", "Archery", "Ranger", "Knowledge", "Weapons"};

void draw_centered(ImDrawList& list, ImFont& font, float size, ImVec2 middle, ImU32 color, const std::string& text)
{
	const ImVec2 extent = font.CalcTextSizeA(size, 10000.0f, 0.0f, text.c_str());
	list.AddText(&font, size, ImVec2(middle.x - extent.x / 2.0f, middle.y - extent.y / 2.0f), color, text.c_str());
}
} // namespace

void GameView::draw_skill_icon(ImDrawList& list, const std::string& name, ImVec2 middle, float radius, bool is_bright)
{
	const world::Skill* const skill = game->get_skill_data().find(name);
	const uint64_t icon = skill ? find_icon(skill->icon) : 0;
	if (icon == 0) return;
	const ImVec2 start(middle.x - radius, middle.y - radius);
	const ImVec2 end(middle.x + radius, middle.y + radius);
	list.AddImageRounded(ImTextureID(icon), start, end, ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), is_bright ? IM_COL32_WHITE : IM_COL32(95, 95, 100, 255), radius);
}

void GameView::draw_skill_description(const world::Skill& skill, ImVec2 start, float width, float scale)
{
	ImDrawList& list = *ImGui::GetForegroundDrawList();
	const GameUi& ui = context.ui;
	const rpg::Hero& hero = game->get_hero(own_player);
	const int level = rpg::get_skill_level(hero, skill.name);
	ImVec2 position = start;
	const auto write = [&](ImFont* font, float size, ImU32 color, const std::string& text)
	{
		const float pixels = size * scale;
		list.AddText(font, pixels, position, color, text.c_str(), nullptr, width);
		position.y += font->CalcTextSizeA(pixels, 10000.0f, width, text.c_str()).y + 4.0f * scale;
	};
	const auto write_level = [&](const char* title, int number, ImU32 color)
	{
		const world::Skill::Level& source = skill.levels[std::size_t(number - 1)];
		std::string text = std::format("{} {}: {}", title, number, source.description);
		if (source.cost > 0) text += std::format(" Costs {} mana.", source.cost);
		if (source.cooldown > 0.0f) text += std::format(" Ready again after {:g} seconds.", source.cooldown);
		write(ui.text, 27.0f, color, text);
	};
	write(ui.title, 40.0f, title_color, skill.name);
	if (level > 0) write_level("Level", level, bright_color);
	const rpg::LearnResult result = rpg::can_learn(hero, game->get_skill_data(), skill.name);
	if (result != rpg::LearnResult::NoMoreLevels && level < int(skill.levels.size())) write_level("Next level", level + 1, text_color);
	switch (result)
	{
		case rpg::LearnResult::Possible: write(ui.text, 27.0f, title_color, "Click to learn it for a point."); break;
		case rpg::LearnResult::NoPoints: write(ui.text, 27.0f, dark_color, rpg::is_dragon_skill(skill.name) ? "You get a point for the dragon with every level." : "You have no points for skills."); break;
		case rpg::LearnResult::LevelTooLow: write(ui.text, 27.0f, bad_color, std::format("You have to be of level {}.", skill.levels[std::size_t(level)].required_level)); break;
		case rpg::LearnResult::NoMoreLevels: write(ui.text, 27.0f, dark_color, "You can't get any better without a trainer."); break;
		case rpg::LearnResult::NotGiven: write(ui.text, 27.0f, dark_color, "Nobody has given you this power yet."); break;
		case rpg::LearnResult::NotThereYet: write(ui.text, 27.0f, bad_color, "This skill isn't possible in this version yet."); break;
	}
	if (level > 0 && !rpg::is_dragon_skill(skill.name) && (skill.levels.front().cost > 0 || skill.levels.front().cooldown > 0.0f)) write(ui.text, 27.0f, dark_color, std::format("Press {} to {} to use it with that key.", context.keys.get_name(KeyAction::Skill1), context.keys.get_name(KeyAction::Skill8)));
	write(ui.text, 24.0f, dark_color, skill.flavor);
}

void GameView::play_skill_video(float seconds)
{
	if (window != Window::Skills || shows_menu) hovered_skill.clear();
	const bool is_new = std::exchange(shown_skill, hovered_skill) != hovered_skill;
	if (is_new) skill_video.stop();
	// one that can't be played isn't tried again all the time
	if (!shown_skill.empty() && !skill_video.is_playing() && (is_new || has_skill_video))
	{
		std::string name = shown_skill;
		std::erase(name, ' ');
		const std::filesystem::path path = video_directory / "Skills" / (name + ".wmv");
		std::error_code error;
		has_skill_video = std::filesystem::exists(path, error) && skill_video.begin(path);
	}
	skill_video.update(seconds);
}

void GameView::draw_skills()
{
	constexpr ImVec2 first(150.0f, 200.0f);
	constexpr ImVec2 distance(144.0f, 107.0f);
	constexpr float icon_radius = 38.0f;
	const GameUi& ui = context.ui;
	ImDrawList& list = *ImGui::GetForegroundDrawList();
	const ImVec2 screen = ImGui::GetIO().DisplaySize;
	// on narrow screens as well
	const float scale = std::min(screen.y / stage_height, screen.x / stage_width);
	const ImVec2 origin((screen.x - stage_width * scale) / 2.0f, (screen.y - stage_height * scale) / 2.0f);
	const auto place = [&](float x, float y) { return ImVec2(origin.x + x * scale, origin.y + y * scale); };
	list.AddRectFilled(ImVec2(0.0f, 0.0f), screen, IM_COL32(12, 12, 15, 235));
	GameUi::draw(list, ui.corners, ImVec2(0.0f, 0.0f), screen.y / stage_height, IM_COL32_WHITE, true);
	GameUi::draw(list, ui.corners, ImVec2(screen.x - ui.corners.width * screen.y / stage_height, 0.0f), screen.y / stage_height);
	GameUi::draw(list, ui.crest, ImVec2((screen.x - ui.crest.width * screen.y / stage_height) / 2.0f, 0.0f), screen.y / stage_height);
	const rpg::Hero& hero = game->get_hero(own_player);
	const int points = shows_dragon_skills ? rpg::get_dragon_points(hero, game->get_skill_data()) : hero.skill_points;
	draw_centered(list, *ui.title, 44.0f * scale, place(stage_width / 2.0f, 96.0f), title_color, std::format("{} - {} {} left", shows_dragon_skills ? "Dragon skills" : "Skills", points, points == 1 ? "point" : "points"));

	const world::Skill* hovered = nullptr;
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	if (game->knows_dragon(own_player))
	{
		const ImVec2 middle = place(1290.0f, 96.0f);
		const std::string text = shows_dragon_skills ? "Skills of the human" : "Skills of the dragon";
		const ImVec2 extent = ui.title->CalcTextSizeA(32.0f * scale, 10000.0f, 0.0f, text.c_str());
		const bool is_over = std::abs(mouse.x - middle.x) < extent.x * 0.55f && std::abs(mouse.y - middle.y) < extent.y * 0.7f;
		draw_centered(list, *ui.title, 32.0f * scale, middle, is_over ? bright_color : title_color, text);
		if (is_over && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) shows_dragon_skills = !shows_dragon_skills;
	}
	else shows_dragon_skills = false;
	for (int column = 0; column < column_count && !shows_dragon_skills; column++) draw_centered(list, *ui.text, 23.0f * scale, place(first.x + distance.x * float(column), first.y - 66.0f), dark_color, schools[std::size_t(column)]);
	for (const auto& [key, skill] : game->get_skill_data().skills)
	{
		if (!skill.place || skill.place->column >= row_count || rpg::is_dragon_skill(key) != shows_dragon_skills) continue;
		// those of the dragon come after the others
		constexpr int dragon_row = 10;
		if (!shows_dragon_skills && skill.place->row >= column_count) continue;
		const ImVec2 middle = shows_dragon_skills ? place(400.0f + 200.0f * float(skill.place->column), 330.0f + 200.0f * float(skill.place->row - dragon_row)) : place(first.x + distance.x * float(skill.place->row), first.y + distance.y * float(skill.place->column));
		const int level = rpg::get_skill_level(hero, key);
		const bool can_learn = rpg::can_learn(hero, game->get_skill_data(), key) == rpg::LearnResult::Possible;
		const float radius = icon_radius * scale;
		const bool is_hovered = std::hypot(mouse.x - middle.x, mouse.y - middle.y) < radius * 1.2f;
		GameUi::draw(list, ui.skill_frame, ImVec2(middle.x - 52.0f * scale, middle.y - 52.0f * scale), scale, rpg::is_supported(key) ? IM_COL32_WHITE : IM_COL32(110, 110, 110, 255));
		draw_skill_icon(list, key, middle, radius, level > 0);
		if (can_learn || is_hovered) list.AddCircle(middle, radius + 3.0f * scale, is_hovered ? bright_color : IM_COL32(255, 180, 80, 170), 0, 2.5f * scale);
		if (level > 0)
		{
			const ImVec2 label(middle.x, middle.y + 42.0f * scale);
			list.AddCircleFilled(label, 15.0f * scale, IM_COL32(20, 20, 24, 255));
			list.AddCircle(label, 15.0f * scale, dark_color, 0, 1.5f * scale);
			draw_centered(list, *ui.title, 25.0f * scale, label, bright_color, std::to_string(level));
		}
		if (is_hovered) hovered = &skill;
	}
	hovered_skill = hovered ? hovered->name : std::string();
	if (!hovered)
	{
		draw_centered(list, *ui.text, 28.0f * scale, place(stage_width / 2.0f, 1000.0f), dark_color, "Point at a skill to read about it.");
		return;
	}
	const bool has_video = skill_video.is_playing() && shown_skill == hovered->name;
	draw_skill_description(*hovered, place(150.0f, 800.0f), (has_video ? 880.0f : 1300.0f) * scale, scale);
	if (has_video)
	{
		const ImVec2 start = place(1080.0f, 812.0f);
		const ImVec2 end = place(1450.0f, 1090.0f);
		skill_video.draw(list, start, end);
		list.AddRect(start, end, dark_color, 0.0f, 0, 2.0f * scale);
	}
	using Kind = game::PlayerInput::Command::Kind;
	if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) input.command = {.kind = Kind::Learn, .number = 0, .slot = hovered->name};
	if (rpg::get_skill_level(hero, hovered->name) == 0 || (hovered->levels.front().cost <= 0 && hovered->levels.front().cooldown <= 0.0f)) return;
	for (uint32_t i = 0; i < hero.slots.size(); i++)
	{
		if (context.keys.was_pressed(KeyAction(std::size_t(KeyAction::Skill1) + i))) input.command = {.kind = Kind::SetSlot, .number = i, .slot = hovered->name};
	}
}

void GameView::draw_skill_bar()
{
	// in the picture of the bar
	constexpr std::array<float, 8> slot_x{92.0f, 169.0f, 246.0f, 326.0f, 405.0f, 482.0f, 561.0f, 639.0f};
	constexpr float slot_y = 42.0f;
	constexpr float slot_radius = 32.0f;
	const rpg::Hero& hero = game->get_hero(own_player);
	const std::array<std::string, 8> slots = rpg::get_slots(hero);
	const GameUi& ui = context.ui;
	ImDrawList& list = *ImGui::GetBackgroundDrawList();
	const ImVec2 screen = ImGui::GetIO().DisplaySize;
	const float scale = screen.y / stage_height;
	const ImVec2 start((screen.x - ui.skill_bar.width * scale) / 2.0f, screen.y - ui.skill_bar.height * scale);
	GameUi::draw(list, ui.skill_bar, start, scale);
	for (std::size_t i = 0; i < slot_x.size(); i++)
	{
		const ImVec2 middle(start.x + (slot_x[i] + slot_radius) * scale, start.y + (slot_y + slot_radius) * scale);
		const float radius = 28.0f * scale;
		if (const std::string& name = slots[i]; !name.empty())
		{
			const bool has_mana = hero.mana >= float(rpg::get_cost(hero, game->get_skill_data(), name));
			draw_skill_icon(list, name, middle, radius, has_mana);
			// what is left of the time shrinks clockwise
			if (const float part = rpg::get_cooldown_part(hero, game->get_skill_data(), name); part > 0.0f)
			{
				constexpr float quarter = std::numbers::pi_v<float> / 2.0f;
				const float from = (1.0f - part) * 4.0f;
				// ImGui only fills shapes without a notch
				for (int side = 0; side < 4; side++)
				{
					if (from >= float(side + 1)) continue;
					list.PathLineTo(middle);
					list.PathArcTo(middle, radius, (std::max(from, float(side)) - 1.0f) * quarter, float(side) * quarter, 12);
					list.PathFillConvex(IM_COL32(0, 0, 0, 170));
				}
			}
		}
		draw_centered(list, *ui.title, 22.0f * scale, ImVec2(middle.x + 22.0f * scale, middle.y + 20.0f * scale), text_color, std::to_string(i + 1));
	}
}
} // namespace app
