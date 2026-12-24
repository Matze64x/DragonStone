#include "app/menu_screen.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <exception>
#include <format>
#include <utility>

#include <SDL3/SDL.h>
#include <spdlog/spdlog.h>

#include "app/product.hpp"
#include "game/records.hpp"
#include "world/episode.hpp"

namespace app
{
namespace
{
// The original's stage. Everything is relative to its height; what is at a side stays there on wider screens.
constexpr float stage_width = 1600.0f;
constexpr float stage_height = 1200.0f;
// where the pillar and its buttons are, from the right side
constexpr ImVec2 panel(642.0f, 190.0f);
constexpr float pillar_x = 881.8f;
constexpr float pillar_edge_x = 904.65f;
constexpr float hidden_x = 958.0f;
constexpr float first_button_y = 121.0f;
constexpr float button_distance = 70.0f;
// how far they come out, which makes the curve
constexpr std::array<float, 10> button_x{40.0f, 80.0f, 120.0f, 140.0f, 160.0f, 180.0f, 190.0f, 200.0f, 210.0f, 220.0f};
constexpr ImVec2 label_offset(122.0f, 13.0f);
constexpr float label_size = 41.0f;

constexpr ImU32 label_color = IM_COL32(222, 205, 170, 255);
constexpr ImU32 selected_color = IM_COL32(255, 244, 214, 255);
constexpr ImU32 disabled_color = IM_COL32(120, 112, 98, 255);
} // namespace

void MenuContext::save_settings() const
{
	try
	{
		app::save_settings(settings, settings_path);
	}
	catch (const std::exception& e)
	{
		spdlog::warn("{}", e.what());
	}
}

void set_fullscreen(bool is_fullscreen)
{
	int count = 0;
	SDL_Window** const windows = SDL_GetWindows(&count);
	if (windows && count > 0) SDL_SetWindowFullscreen(windows[0], is_fullscreen);
	SDL_free(static_cast<void*>(windows));
}

void MenuScreen::open(Page page)
{
	pages = {page};
	show_page();
}

bool MenuScreen::shows_saves() const
{
	return !pages.empty() && (pages.back() == Page::Load || pages.back() == Page::Save || pages.back() == Page::Overwrite || pages.back() == Page::Delete);
}

void MenuScreen::update()
{
	if (shows_saves()) saves.update();
}

void MenuScreen::go_back()
{
	pages.pop_back();
	show_page();
}

void MenuScreen::show_page()
{
	using Kind = Action::Kind;
	buttons.clear();
	seconds = 0.0f;
	selected.reset();
	const std::vector<std::filesystem::path> all_saves = context.saves.find_all();
	const auto add = [&](std::string text, Kind kind) -> Button& { return buttons.emplace_back(Button{.text = std::move(text), .page = {}, .action = {.kind = kind, .save = {}}}); };
	const auto add_page = [&](std::string text, Page page) -> Button& { return buttons.emplace_back(Button{.text = std::move(text), .page = page, .action = {}}); };
	const auto add_newest = [&](std::string text)
	{
		if (!all_saves.empty()) add(std::move(text), Kind::Load).action.save = all_saves.front();
	};
	switch (pages.back())
	{
		case Page::Main:
			add_newest("Continue");
			add("New Game - Divinity 2", Kind::Begin);
			add("New Game - Flames of Vengeance", Kind::Begin).action.episode = world::Episode::FlamesOfVengeance;
			add_page("Load Game", Page::Load).is_enabled = !all_saves.empty();
			add_page("Options", Page::Options);
			if (context.updates && context.updates->get_status().can_install) add("Install the new version", Kind::InstallUpdate);
			add("Exit game", Kind::Quit);
			break;
		case Page::Pause:
			add("Continue", Kind::Resume);
			add_page("Save Game", Page::Save);
			add_page("Load Game", Page::Load).is_enabled = !all_saves.empty();
			add_page("Options", Page::Options);
			add("Exit to Main menu", Kind::Leave);
			break;
		case Page::End:
			add_newest("Load the last game");
			add_page("Load Game", Page::Load).is_enabled = !all_saves.empty();
			add("Exit to Main menu", Kind::Leave);
			break;
		case Page::Load:
			add("Load", Kind::Load).needs_save = true;
			add_page("Delete", Page::Delete).needs_save = true;
			break;
		case Page::Save:
			add("New saved game", Kind::Save);
			add_page("Overwrite", Page::Overwrite).needs_save = true;
			add_page("Delete", Page::Delete).needs_save = true;
			break;
		case Page::Overwrite: add("Yes, overwrite it", Kind::Save).needs_save = true; break;
		case Page::Delete:
			add("Yes, delete it", Kind::None).needs_save = true;
			buttons.back().deletes = true;
			break;
		case Page::Options:
			add("Full screen", Kind::None).setting = &Settings::is_fullscreen;
			add("Music", Kind::None).volume = &Settings::music_volume;
			add("Speech", Kind::None).volume = &Settings::speech_volume;
			add("Sounds", Kind::None).volume = &Settings::effect_volume;
			if (context.updates) add("Update automatically", Kind::None).setting = &Settings::updates_automatically;
			add_page("Controls", Page::Controls);
			break;
		case Page::Controls: break;
	}
	if (pages.size() > 1) add(pages.back() == Page::Overwrite || pages.back() == Page::Delete ? "No" : "Back", Kind::None);
}

MenuScreen::Action MenuScreen::choose(const Button& button)
{
	context.sounds.post("buttonPressed");
	if (button.volume)
	{
		constexpr float step = 0.2f;
		float& value = context.settings.*button.volume;
		value = value > 0.99f ? 0.0f : std::min(value + step, 1.0f);
		context.save_settings();
		context.sounds.set_volumes(context.settings);
		return {};
	}
	if (button.setting)
	{
		bool& value = context.settings.*button.setting;
		value = !value;
		context.save_settings();
		if (button.setting == &Settings::is_fullscreen) set_fullscreen(value);
		else if (context.updates) context.updates->set_automatic(value);
		return {};
	}
	if (button.page)
	{
		// the questions are about the same list
		const bool had_saves = shows_saves();
		pages.push_back(*button.page);
		if (shows_saves() && !had_saves) saves.open();
		show_page();
		return {};
	}
	if (button.deletes)
	{
		try
		{
			if (saves.get_selected()) context.saves.remove(*saves.get_selected());
		}
		catch (const std::exception& e)
		{
			spdlog::error("{}", e.what());
		}
		go_back();
		saves.open();
		return {};
	}
	Action action = button.action;
	if (button.needs_save && saves.get_selected()) action.save = *saves.get_selected();
	if (action.kind == Action::Kind::None) go_back();
	return action;
}

void MenuScreen::draw_backdrop() const
{
	const GameUi& ui = context.ui;
	ImDrawList& list = *ImGui::GetBackgroundDrawList();
	const ImVec2 screen = ImGui::GetIO().DisplaySize;
	const float scale = screen.y / stage_height;
	const bool is_main = pages.front() == Page::Main;
	if (is_main)
	{
		list.AddRectFilled(ImVec2(0.0f, 0.0f), screen, IM_COL32(20, 19, 21, 255));
		const GameUi::Picture& backdrop = ui.backdrop;
		const float cover = std::max(scale, screen.x / std::max(backdrop.width, 1.0f));
		// on narrow screens, its left side with the picture stays
		GameUi::draw(list, backdrop, ImVec2(std::min((screen.x - backdrop.width * cover) / 2.0f, 0.0f), (screen.y - backdrop.height * cover) / 2.0f), cover);
		const float strip_scale = screen.x / std::max(ui.strip.width, 1.0f);
		GameUi::draw(list, ui.strip, ImVec2(0.0f, 0.0f), strip_scale);
		GameUi::draw(list, ui.strip, ImVec2(0.0f, screen.y - ui.strip.height * strip_scale), strip_scale);
	}
	else list.AddRectFilled(ImVec2(0.0f, 0.0f), screen, IM_COL32(0, 0, 0, 150));
	GameUi::draw(list, ui.corners, ImVec2(0.0f, 0.0f), scale, IM_COL32_WHITE, true);
	GameUi::draw(list, ui.corners, ImVec2(screen.x - ui.corners.width * scale, 0.0f), scale);
	GameUi::draw(list, ui.crest, ImVec2((screen.x - ui.crest.width * scale) / 2.0f, 0.0f), scale);
	if (is_main) GameUi::draw(list, ui.logo, ImVec2((screen.x - ui.logo.width * scale) / 2.0f, 82.0f * scale), scale);
	if (pages.back() == Page::End)
	{
		const char* const text = "You have died";
		const float size = 64.0f * scale;
		const ImVec2 extent = ui.title->CalcTextSizeA(size, screen.x, 0.0f, text);
		list.AddText(ui.title, size, ImVec2((screen.x - extent.x) / 2.0f, 150.0f * scale), selected_color, text);
	}
	std::string version = std::format("{} {}", product_name, product_version);
	if (const std::string status = context.updates ? context.updates->get_status().text : std::string(); is_main && !status.empty()) version += "   " + status;
	const float size = 27.0f * scale;
	const float width = ui.text->CalcTextSizeA(size, screen.x, 0.0f, version.c_str()).x;
	list.AddText(ui.text, size, ImVec2(screen.x - 120.0f * scale - width, screen.y - 105.0f * scale), disabled_color, version.c_str());
}

void MenuScreen::draw_controls() const
{
	constexpr std::array<std::pair<const char*, const char*>, 15> controls{{{"W A S D", "Move"}, {"Mouse", "Look around"}, {"Mouse wheel", "Distance of the camera"}, {"Left mouse button", "Attack"}, {"Space", "Jump, go on in dialogs"}, {"E", "Talk, open and use"}, {"1 - 8", "Skills, answers in dialogs"}, {"K", "Skill tree"}, {"I", "Inventory"}, {"L", "Quests"}, {"H, M", "Restore health, mana"}, {"R", "Take all"}, {"Tab", "Walk or run"}, {"F5, F9", "Save, load the last game"}, {"Escape", "Menu, skip videos"}}};
	ImDrawList& list = *ImGui::GetBackgroundDrawList();
	const ImVec2 screen = ImGui::GetIO().DisplaySize;
	const float scale = screen.y / stage_height;
	const float size = 32.0f * scale;
	const float line = 48.0f * scale;
	const ImVec2 start(110.0f * scale, 330.0f * scale);
	const float margin = 30.0f * scale;
	list.AddRectFilled(ImVec2(start.x - margin, start.y - margin), ImVec2(start.x + 700.0f * scale, start.y + line * float(controls.size()) + margin), IM_COL32(0, 0, 0, 190), margin * 0.3f);
	for (std::size_t i = 0; i < controls.size(); i++)
	{
		const float y = start.y + line * float(i);
		list.AddText(context.ui.text, size, ImVec2(start.x, y), selected_color, controls[i].first);
		list.AddText(context.ui.text, size, ImVec2(start.x + 270.0f * scale, y), label_color, controls[i].second);
	}
}

std::optional<std::size_t> MenuScreen::draw_buttons()
{
	constexpr float slide_seconds = 0.35f;
	constexpr float delay_seconds = 0.06f;
	const GameUi& ui = context.ui;
	ImDrawList& list = *ImGui::GetBackgroundDrawList();
	const ImVec2 screen = ImGui::GetIO().DisplaySize;
	const float scale = screen.y / stage_height;
	const auto place = [&](float x, float y) { return ImVec2(screen.x - (stage_width - panel.x - x) * scale, (panel.y + y) * scale); };
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	const bool has_mouse_moved = ImGui::GetIO().MouseDelta.x != 0.0f || ImGui::GetIO().MouseDelta.y != 0.0f || ImGui::IsMouseClicked(ImGuiMouseButton_Left);
	std::optional<std::size_t> chosen;
	GameUi::draw(list, ui.pillar, place(pillar_x, 0.0f), scale);
	list.PushClipRect(ImVec2(0.0f, 0.0f), ImVec2(place(pillar_edge_x + 30.0f, 0.0f).x, screen.y));
	for (std::size_t i = 0; i < std::min(buttons.size(), button_x.size()); i++)
	{
		const Button& button = buttons[i];
		// fast at first
		const float part = std::clamp((seconds - delay_seconds * float(i)) / slide_seconds, 0.0f, 1.0f);
		const float x = hidden_x + (button_x[i] - hidden_x) * (1.0f - (1.0f - part) * (1.0f - part));
		const ImVec2 start = place(x, first_button_y + button_distance * float(i));
		const ImVec2 end(place(pillar_x, 0.0f).x, start.y + 66.0f * scale);
		const bool is_hovered = button.is_enabled && mouse.x >= start.x && mouse.x < end.x && mouse.y >= start.y && mouse.y < end.y;
		if (is_hovered && has_mouse_moved) selected = i;
		else if (selected == i && !is_hovered && has_mouse_moved) selected.reset();
		if (is_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) chosen = i;
		GameUi::draw(list, ui.button, start, scale);
		if (selected == i)
		{
			constexpr ImU32 bright = IM_COL32(250, 170, 90, 120);
			constexpr ImU32 dark = IM_COL32(250, 120, 40, 0);
			list.AddRectFilledMultiColor(ImVec2(start.x + 34.0f * scale, start.y + 19.0f * scale), ImVec2(end.x, start.y + 49.0f * scale), bright, dark, dark, bright);
		}
		std::string text = button.text;
		if (button.setting) text += context.settings.*button.setting ? ": on" : ": off";
		if (button.volume) text += std::format(": {} %", std::lround(context.settings.*button.volume * 100.0f));
		// long ones become smaller
		const float width = end.x - start.x - (label_offset.x + 20.0f) * scale;
		float size = label_size * scale;
		const float needed = ui.title->CalcTextSizeA(size, screen.x * 4.0f, 0.0f, text.c_str()).x;
		if (needed > width && part >= 1.0f) size *= width / needed;
		const ImVec2 label(start.x + label_offset.x * scale, start.y + label_offset.y * scale + (label_size * scale - size) / 2.0f);
		list.AddText(ui.title, size, label, !button.is_enabled ? disabled_color : selected == i ? selected_color : label_color, text.c_str());
	}
	list.PopClipRect();
	GameUi::draw(list, ui.pillar_edge, place(pillar_edge_x, 0.0f), scale);
	return chosen;
}

MenuScreen::Action MenuScreen::draw(bool can_save)
{
	constexpr float max_step = 0.05f;
	seconds += std::min(ImGui::GetIO().DeltaTime, max_step);
	// it may be ready only now
	if (pages.size() == 1 && pages.back() == Page::Main && context.updates && context.updates->get_status().can_install && std::ranges::none_of(buttons, [](const Button& button) { return button.action.kind == Action::Kind::InstallUpdate; }))
	{
		const float last_seconds = seconds;
		show_page();
		seconds = last_seconds;
	}
	for (Button& button : buttons)
	{
		const bool saves_game = button.action.kind == Action::Kind::Save || button.page == Page::Save || button.page == Page::Overwrite;
		if (saves_game) button.is_enabled = can_save;
		if (button.needs_save) button.is_enabled = saves.get_selected() && (!saves_game || can_save) && (button.action.kind != Action::Kind::Load || saves.can_load());
	}
	draw_backdrop();
	if (pages.back() == Page::Controls) draw_controls();
	const bool is_question = pages.back() == Page::Overwrite || pages.back() == Page::Delete;
	bool is_save_chosen = false;
	if (shows_saves())
	{
		const ImVec2 screen = ImGui::GetIO().DisplaySize;
		const float scale = screen.y / stage_height;
		is_save_chosen = saves.draw(screen.x - (stage_width - panel.x - button_x.front() + 30.0f) * scale, scale, !is_question);
		if (is_question)
		{
			const char* const text = pages.back() == Page::Delete ? "Delete this saved game?" : "Overwrite this saved game?";
			ImGui::GetBackgroundDrawList()->AddText(context.ui.title, 48.0f * scale, ImVec2(90.0f * scale, 128.0f * scale), selected_color, text);
		}
	}
	std::optional<std::size_t> chosen = draw_buttons();
	// the same as the button for it
	if (is_save_chosen)
	{
		const auto button = std::ranges::find_if(buttons, [](const Button& other) { return other.needs_save && other.is_enabled; });
		if (button != buttons.end()) chosen = std::size_t(button - buttons.begin());
	}
	const int direction = int(ImGui::IsKeyPressed(ImGuiKey_DownArrow)) - int(ImGui::IsKeyPressed(ImGuiKey_UpArrow));
	const bool has_any = std::ranges::any_of(buttons, &Button::is_enabled);
	if (direction != 0 && has_any)
	{
		const int count = int(buttons.size());
		int next = selected ? int(*selected) : direction > 0 ? -1 : count;
		do next = (next + direction + count) % count;
		while (!buttons[std::size_t(next)].is_enabled);
		selected = std::size_t(next);
	}
	if (selected && selected != last_selected) context.sounds.post("buttonRollOver");
	last_selected = selected;
	if (selected && (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false))) chosen = selected;
	// the one that opened the menu doesn't close it
	if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) && seconds > 0.1f)
	{
		if (pages.size() > 1) go_back();
		else if (pages.back() == Page::Pause) return {.kind = Action::Kind::Resume, .save = {}};
		return {};
	}
	return chosen ? choose(Button(buttons[*chosen])) : Action{};
}

void draw_loading_screen(const GameUi& ui)
{
	ImDrawList& list = *ImGui::GetForegroundDrawList();
	const ImVec2 screen = ImGui::GetIO().DisplaySize;
	const float scale = screen.y / stage_height;
	list.AddRectFilled(ImVec2(0.0f, 0.0f), screen, IM_COL32(10, 10, 12, 255));
	const float frame_scale = std::min(scale, screen.x * 0.9f / std::max(ui.loading_frame.width, 1.0f));
	GameUi::draw(list, ui.loading_frame, ImVec2((screen.x - ui.loading_frame.width * frame_scale) / 2.0f, (screen.y - ui.loading_frame.height * frame_scale) / 2.0f), frame_scale);
	const char* const text = "Loading...";
	const float size = 48.0f * scale;
	const ImVec2 extent = ui.title->CalcTextSizeA(size, screen.x, 0.0f, text);
	list.AddText(ui.title, size, ImVec2((screen.x - extent.x) / 2.0f, (screen.y - extent.y) / 2.0f + 10.0f * scale), label_color, text);
}
} // namespace app
