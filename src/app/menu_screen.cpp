#include "app/menu_screen.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <exception>
#include <format>
#include <span>
#include <string>
#include <utility>

#include <SDL3/SDL.h>
#include <spdlog/spdlog.h>

#include "app/crash_report.hpp"
#include "app/version_note.hpp"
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
	return !pages.empty() && (pages.back() == Page::Load || pages.back() == Page::Save || pages.back() == Page::Overwrite || pages.back() == Page::Delete || pages.back() == Page::Join);
}

bool MenuScreen::shows_options() const
{
	return pages.back() == Page::Graphics || pages.back() == Page::Sound || pages.back() == Page::Controls;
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
			add_page("Join others", Page::Join);
			add_page("Options", Page::Options);
			add("Exit game", Kind::Quit);
			if (context.crash_report) add("Show the crash report", Kind::None).shows_report = true;
			break;
		case Page::Pause:
			add("Continue", Kind::Resume);
			add_page("Save Game", Page::Save);
			add_page("Load Game", Page::Load).is_enabled = !all_saves.empty();
			add_page("Play together", Page::Together);
			add_page("Options", Page::Options);
			add("Exit to Main menu", Kind::Leave);
			break;
		case Page::End:
			add_newest("Load the last game");
			add_page("Load Game", Page::Load).is_enabled = !all_saves.empty();
			add("Exit to Main menu", Kind::Leave);
			break;
		case Page::Join:
			add("Join with this hero", Kind::Join).needs_save = true;
			add("Join with a new hero", Kind::Join);
			break;
		case Page::Together:
			add("Let others join", Kind::Open);
			add("Play alone again", Kind::Close);
			for (const std::pair<uint32_t, std::string>& guest : guests) add_page("Remove " + guest.second, Page::Remove).action.guest = guest;
			break;
		case Page::Remove: add("Yes, remove " + asked_guest.second, Kind::Remove).action.guest = asked_guest; break;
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
			add_page("Graphics", Page::Graphics);
			add_page("Sound", Page::Sound);
			add_page("Controls", Page::Controls);
			break;
		case Page::Graphics:
		case Page::Sound: break;
		case Page::Controls: add("The usual keys", Kind::None).resets_keys = true; break;
	}
	if (pages.size() > 1) add(pages.back() == Page::Overwrite || pages.back() == Page::Delete || pages.back() == Page::Remove ? "No" : "Back", Kind::None);
}

MenuScreen::Action MenuScreen::choose(const Button& button)
{
	context.sounds.post("buttonPressed");
	notice.clear();
	if (button.resets_keys)
	{
		options.reset_keys();
		return {};
	}
	if (button.shows_report)
	{
		if (context.crash_report) open_directory(*std::exchange(context.crash_report, std::nullopt));
		show_page();
		return {};
	}
	if (button.page)
	{
		// the questions are about the same list
		const bool had_saves = shows_saves();
		if (*button.page == Page::Remove) asked_guest = button.action.guest;
		pages.push_back(*button.page);
		if (shows_saves() && !had_saves) saves.open();
		if (*button.page == Page::Join)
		{
			std::snprintf(address.data(), address.size(), "%s", context.settings.last_address.c_str());
			std::snprintf(player_name.data(), player_name.size(), "%s", context.settings.player_name.c_str());
		}
		if (*button.page == Page::Graphics) options.open(OptionsPanel::Page::Graphics);
		if (*button.page == Page::Sound) options.open(OptionsPanel::Page::Sound);
		if (*button.page == Page::Controls) options.open(OptionsPanel::Page::Controls);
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
	if (action.kind == Action::Kind::None || action.kind == Action::Kind::Remove) go_back();
	if (action.kind == Action::Kind::Join)
	{
		action.address = address.data();
		context.settings.last_address = action.address;
		context.settings.player_name = player_name.data();
		context.save_settings();
	}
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
	if (is_main && pages.back() != Page::Join) GameUi::draw(list, ui.logo, ImVec2((screen.x - ui.logo.width * scale) / 2.0f, 82.0f * scale), scale);
	if (pages.back() == Page::End)
	{
		const char* const text = "You have died";
		const float size = 64.0f * scale;
		const ImVec2 extent = ui.title->CalcTextSizeA(size, screen.x, 0.0f, text);
		list.AddText(ui.title, size, ImVec2((screen.x - extent.x) / 2.0f, 150.0f * scale), selected_color, text);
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

void MenuScreen::draw_join_fields()
{
	const float scale = ImGui::GetIO().DisplaySize.y / stage_height;
	const auto draw_field = [&](const char* id, const char* title, float x, float width, std::span<char> text)
	{
		constexpr float text_size = 32.0f;
		constexpr float y = 128.0f;
		ImGui::GetBackgroundDrawList()->AddText(context.ui.text, text_size * scale, ImVec2(x * scale, y * scale), label_color, title);
		const float title_width = context.ui.text->CalcTextSizeA(text_size * scale, 10000.0f, 0.0f, title).x;
		ImGui::SetNextWindowPos(ImVec2(x * scale + title_width + 14.0f * scale, (y - 8.0f) * scale));
		ImGui::SetNextWindowSize(ImVec2(width * scale, (text_size + 18.0f) * scale));
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
		ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1.0f, 1.0f));
		ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10.0f * scale, 8.0f * scale));
		ImGui::Begin(id, nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
		ImGui::PushFont(context.ui.text);
		ImGui::SetWindowFontScale(text_size * scale / context.ui.text->FontSize);
		ImGui::SetNextItemWidth(width * scale);
		ImGui::InputText("##text", text.data(), text.size());
		ImGui::PopFont();
		ImGui::End();
		ImGui::PopStyleVar(4);
	};
	draw_field("join address", "Address", 70.0f, 330.0f, address);
	draw_field("join name", "Your name", 560.0f, 230.0f, player_name);
}

void MenuScreen::draw_together(const Together& together) const
{
	constexpr float text_size = 30.0f;
	const ImVec2 screen = ImGui::GetIO().DisplaySize;
	const float scale = screen.y / stage_height;
	ImDrawList& list = *ImGui::GetBackgroundDrawList();
	std::vector<std::string> lines = together.lines;
	if (!together.is_open) lines = {"Up to three others can play this story with you.", "They bring the heroes of their own saved games.", "", "They need the same version of this program and of the game,", "and one of the addresses that are shown here afterwards."};
	const ImVec2 start(70.0f * scale, 190.0f * scale);
	const ImVec2 end(std::max(screen.x - (stage_width - panel.x - button_x.front() + 30.0f) * scale, start.x + 300.0f * scale), start.y + (40.0f + 44.0f * float(lines.size())) * scale);
	list.AddRectFilled(start, end, IM_COL32(0, 0, 0, 170), 8.0f * scale);
	for (std::size_t i = 0; i < lines.size(); i++)
	{
		const float needed = context.ui.text->CalcTextSizeA(text_size * scale, 10000.0f, 0.0f, lines[i].c_str()).x;
		const float size = text_size * scale * std::min(1.0f, (end.x - start.x - 40.0f * scale) / std::max(needed, 1.0f));
		list.AddText(context.ui.text, size, ImVec2(start.x + 20.0f * scale, start.y + (20.0f + 44.0f * float(i)) * scale), label_color, lines[i].c_str());
	}
}

MenuScreen::Action MenuScreen::draw(bool can_save, const Together& together)
{
	constexpr float max_step = 0.05f;
	seconds += std::min(ImGui::GetIO().DeltaTime, max_step);
	if (guests != together.guests)
	{
		guests = together.guests;
		// the bars don't have to slide out again
		const float shown_seconds = seconds;
		if (pages.back() == Page::Together) show_page();
		seconds = shown_seconds;
	}
	for (Button& button : buttons)
	{
		const bool saves_game = button.action.kind == Action::Kind::Save || button.page == Page::Save || button.page == Page::Overwrite;
		if (saves_game) button.is_enabled = can_save;
		if (button.needs_save) button.is_enabled = saves.get_selected() && (!saves_game || can_save) && ((button.action.kind != Action::Kind::Load && button.action.kind != Action::Kind::Join) || saves.can_load()) && (button.action.kind != Action::Kind::Join || address[0] != 0);
		if (button.action.kind == Action::Kind::Join && !button.needs_save) button.is_enabled = address[0] != 0;
		// the story belongs to the host
		if (together.is_guest && (button.page == Page::Load || button.page == Page::Save)) button.is_enabled = false;
		if (button.action.kind == Action::Kind::Open) button.is_enabled = !together.is_open;
		if (button.action.kind == Action::Kind::Close) button.is_enabled = together.is_open && !together.is_guest;
	}
	draw_backdrop();
	if (pages.back() == Page::Join) draw_join_fields();
	if (pages.back() == Page::Together) draw_together(together);
	if (!notice.empty())
	{
		const ImVec2 screen = ImGui::GetIO().DisplaySize;
		const float scale = screen.y / stage_height;
		ImDrawList& list = *ImGui::GetBackgroundDrawList();
		constexpr float width = 620.0f;
		const ImVec2 start(70.0f * scale, 560.0f * scale);
		const ImVec2 extent = context.ui.text->CalcTextSizeA(34.0f * scale, 100000.0f, width * scale, notice.c_str());
		list.AddRectFilled(ImVec2(start.x - 20.0f * scale, start.y - 16.0f * scale), ImVec2(start.x + extent.x + 20.0f * scale, start.y + extent.y + 16.0f * scale), IM_COL32(0, 0, 0, 190), 8.0f * scale);
		list.AddText(context.ui.text, 34.0f * scale, start, selected_color, notice.c_str(), nullptr, width * scale);
	}
	if (pages.back() == Page::Remove)
	{
		const float scale = ImGui::GetIO().DisplaySize.y / stage_height;
		ImGui::GetBackgroundDrawList()->AddText(context.ui.title, 48.0f * scale, ImVec2(90.0f * scale, 190.0f * scale), selected_color, std::format("Remove {} from the game?", asked_guest.second).c_str());
		ImGui::GetBackgroundDrawList()->AddText(context.ui.text, 30.0f * scale, ImVec2(90.0f * scale, 260.0f * scale), label_color, "That player keeps the hero, but can't join this game again.");
	}
	const bool was_choosing_key = options.is_choosing_key();
	const bool installs_update = draw_version_note(context, pages.front() == Page::Main);
	if (shows_options())
	{
		const ImVec2 screen = ImGui::GetIO().DisplaySize;
		const float scale = screen.y / stage_height;
		options.draw(screen.x - (stage_width - panel.x - button_x.front() + 30.0f) * scale, scale);
	}
	if (installs_update) return {.kind = Action::Kind::InstallUpdate, .save = {}};
	// everything that is pressed is for the options now
	if (was_choosing_key)
	{
		draw_buttons();
		return {};
	}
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
	const bool is_typing = ImGui::GetIO().WantTextInput;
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
	if (selected && !is_typing && (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false))) chosen = selected;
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
