#include "app/options_panel.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>

#include "app/menu_screen.hpp"
#include "app/stage.hpp"

namespace app
{
namespace
{
constexpr ImU32 text_color = IM_COL32(222, 205, 170, 255);
constexpr ImU32 bright_color = IM_COL32(255, 244, 214, 255);
constexpr ImU32 title_color = IM_COL32(255, 200, 110, 255);
constexpr ImU32 dim_color = IM_COL32(150, 140, 120, 255);
constexpr ImU32 panel_color = IM_COL32(0, 0, 0, 190);
constexpr ImU32 field_color = IM_COL32(60, 50, 38, 200);
constexpr ImU32 hover_color = IM_COL32(120, 85, 45, 220);
constexpr float row_height = 48.0f;
constexpr float text_size = 29.0f;
constexpr float margin = 24.0f;
constexpr float top = 190.0f;
constexpr float bottom = 1030.0f;
} // namespace

void OptionsPanel::open(Page next)
{
	page = next;
	scroll = 0.0f;
	dragged.reset();
	message.clear();
	stop_choosing();
}

void OptionsPanel::stop_choosing()
{
	context.keys.stop_choosing();
	choice.reset();
}

void OptionsPanel::reset_keys()
{
	stop_choosing();
	context.keys.reset();
	context.settings.keys = context.keys.get_map();
	message = "All keys are as they were at the beginning.";
	context.save_settings();
}

void OptionsPanel::keep()
{
	context.sounds.set_volumes(context.settings);
	has_changed = true;
}

bool OptionsPanel::is_row_visible(const Rows& rows) const
{
	return rows.y > rows.start.y - row_height * rows.scale && rows.y < rows.end.y;
}

void OptionsPanel::draw_group(Rows& rows, const char* title) const
{
	draw_line(rows.list, *context.ui.title, 33.0f * rows.scale, ImVec2(rows.start.x, rows.y + row_height * 0.55f * rows.scale), title_color, title);
	rows.y += row_height * rows.scale;
	rows.number++;
}

void OptionsPanel::draw_switch(Rows& rows, const char* title, bool& value)
{
	const float height = row_height * rows.scale;
	const ImVec2 start(rows.start.x, rows.y);
	const ImVec2 end(rows.end.x, rows.y + height);
	const float middle = start.y + height / 2.0f;
	const bool is_hovered = is_mouse_in(start, end);
	const float size = 28.0f * rows.scale;
	const ImVec2 box(end.x - size, middle - size / 2.0f);
	draw_line(rows.list, *context.ui.text, text_size * rows.scale, ImVec2(start.x, middle), is_hovered ? bright_color : text_color, title);
	rows.list.AddRectFilled(box, ImVec2(box.x + size, box.y + size), is_hovered ? hover_color : field_color, 4.0f * rows.scale);
	rows.list.AddRect(box, ImVec2(box.x + size, box.y + size), dim_color, 4.0f * rows.scale);
	if (value)
	{
		rows.list.PathLineTo(ImVec2(box.x + size * 0.22f, box.y + size * 0.52f));
		rows.list.PathLineTo(ImVec2(box.x + size * 0.43f, box.y + size * 0.75f));
		rows.list.PathLineTo(ImVec2(box.x + size * 0.80f, box.y + size * 0.25f));
		rows.list.PathStroke(title_color, 0, 3.5f * rows.scale);
	}
	if (is_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
	{
		value = !value;
		context.sounds.post("buttonPressed");
		keep();
	}
	rows.y += height;
	rows.number++;
}

void OptionsPanel::draw_slider(Rows& rows, const char* title, float& value, float min, float max)
{
	const float height = row_height * rows.scale;
	const float middle = rows.y + height / 2.0f;
	const float number_width = 90.0f * rows.scale;
	const ImVec2 start(rows.start.x + (rows.end.x - rows.start.x) * 0.42f, middle - 7.0f * rows.scale);
	const ImVec2 end(rows.end.x - number_width, middle + 7.0f * rows.scale);
	const bool is_hovered = is_mouse_in(ImVec2(start.x - 10.0f * rows.scale, rows.y), ImVec2(end.x + 10.0f * rows.scale, rows.y + height));
	if (is_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) dragged = rows.number;
	if (dragged == rows.number)
	{
		constexpr float step = 0.05f;
		const float part = std::clamp((ImGui::GetIO().MousePos.x - start.x) / (end.x - start.x), 0.0f, 1.0f);
		const float next = std::clamp(std::round((min + part * (max - min)) / step) * step, min, max);
		if (next != value)
		{
			value = next;
			keep();
		}
	}
	const float x = start.x + (value - min) / (max - min) * (end.x - start.x);
	const bool is_bright = is_hovered || dragged == rows.number;
	draw_line(rows.list, *context.ui.text, text_size * rows.scale, ImVec2(rows.start.x, middle), is_bright ? bright_color : text_color, title);
	rows.list.AddRectFilled(start, end, field_color, 7.0f * rows.scale);
	rows.list.AddRectFilled(start, ImVec2(x, end.y), IM_COL32(190, 130, 60, 255), 7.0f * rows.scale);
	rows.list.AddCircleFilled(ImVec2(x, middle), 13.0f * rows.scale, is_bright ? bright_color : text_color);
	draw_line(rows.list, *context.ui.text, text_size * rows.scale, ImVec2(rows.end.x, middle), is_bright ? bright_color : text_color, std::format("{} %", std::lround(value * 100.0f)), Alignment::Right);
	rows.y += height;
	rows.number++;
}

void OptionsPanel::draw_key(Rows& rows, KeyAction action)
{
	const float height = row_height * rows.scale;
	const float middle = rows.y + height / 2.0f;
	const float field_width = (rows.end.x - rows.start.x) * 0.24f;
	const float gap = 8.0f * rows.scale;
	if (is_row_visible(rows))
	{
		draw_line(rows.list, *context.ui.text, text_size * rows.scale, ImVec2(rows.start.x, middle), text_color, key_actions[std::size_t(action)].name, Alignment::Left, rows.end.x - rows.start.x - 2.0f * field_width - 3.0f * gap);
		for (std::size_t i = 0; i < 2; i++)
		{
			const ImVec2 start(rows.end.x - field_width * float(2 - i) - (i == 0 ? gap : 0.0f), rows.y + 3.0f * rows.scale);
			const ImVec2 end(start.x + field_width, rows.y + height - 3.0f * rows.scale);
			const bool is_chosen = choice && choice->action == action && choice->index == i;
			const bool is_hovered = !choice && is_mouse_in(start, end) && is_mouse_in(rows.start, rows.end);
			rows.list.AddRectFilled(start, end, is_chosen ? IM_COL32(170, 105, 40, 255) : is_hovered ? hover_color : field_color, 5.0f * rows.scale);
			const std::string name = is_chosen ? "Press a key" : get_key_name(context.keys.get_map()[std::size_t(action)][i]);
			draw_line(rows.list, *context.ui.text, 26.0f * rows.scale, ImVec2((start.x + end.x) / 2.0f, middle), is_chosen || is_hovered ? bright_color : text_color, name.empty() ? "-" : name, Alignment::Middle, field_width * 0.9f);
			if (!is_hovered) continue;
			if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
			{
				choice = Choice{.action = action, .index = i};
				context.keys.start_choosing();
				message = "Press the new key or mouse button, or Escape to leave it as it is.";
				context.sounds.post("buttonPressed");
			}
			// without a key
			else if (ImGui::IsMouseClicked(ImGuiMouseButton_Right) && context.keys.can_bind(action, i, 0))
			{
				context.keys.bind(action, i, 0);
				context.settings.keys = context.keys.get_map();
				message.clear();
				keep();
			}
		}
	}
	rows.y += height;
	rows.number++;
}

void OptionsPanel::draw(float right, float scale)
{
	const ImVec2 start(70.0f * scale, top * scale);
	const ImVec2 end(std::max(right, start.x + 300.0f * scale), bottom * scale);
	ImDrawList& list = *ImGui::GetBackgroundDrawList();
	list.AddRectFilled(start, end, panel_color, 8.0f * scale);
	if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) dragged.reset();
	if (choice)
	{
		if (const std::optional<KeyCode> key = context.keys.take_chosen_key())
		{
			message.clear();
			if (*key != KeyCode(SDLK_ESCAPE) || choice->action == KeyAction::Menu)
			{
				if (!context.keys.can_bind(choice->action, choice->index, *key)) message = "The menu needs a key.";
				else if (const std::optional<KeyAction> old = context.keys.bind(choice->action, choice->index, *key)) message = std::format("{} was the key for \"{}\" before.", get_key_name(*key), key_actions[std::size_t(*old)].name);
				context.settings.keys = context.keys.get_map();
				keep();
			}
			// the menu may still get the same key in this frame
			choice.reset();
			context.keys.stop_choosing();
		}
	}
	const float message_height = page == Page::Controls ? 50.0f * scale : 0.0f;
	Rows rows{.list = list, .start = ImVec2(start.x + margin * scale, start.y + margin * scale), .end = ImVec2(end.x - margin * scale, end.y - margin * scale - message_height), .scale = scale};
	Settings& settings = context.settings;
	list.PushClipRect(ImVec2(start.x, rows.start.y), ImVec2(end.x, rows.end.y));
	rows.y = rows.start.y - scroll;
	switch (page)
	{
		case Page::Graphics:
		{
			draw_group(rows, "Graphics");
			const bool was_fullscreen = settings.is_fullscreen;
			draw_switch(rows, "Full screen", settings.is_fullscreen);
			if (settings.is_fullscreen != was_fullscreen) set_fullscreen(settings.is_fullscreen);
			draw_slider(rows, "Brightness", settings.brightness, 0.5f, 1.5f);
			break;
		}
		case Page::Sound:
			draw_group(rows, "Sound");
			draw_slider(rows, "Music", settings.music_volume, 0.0f, 1.0f);
			draw_slider(rows, "Speech", settings.speech_volume, 0.0f, 1.0f);
			draw_slider(rows, "Sounds", settings.effect_volume, 0.0f, 1.0f);
			break;
		case Page::Controls:
			draw_group(rows, "Mouse");
			draw_slider(rows, "Speed", settings.mouse_speed, 0.2f, 3.0f);
			draw_switch(rows, "Up is down", settings.inverts_mouse);
			for (std::size_t i = 0; i < key_action_count; i++)
			{
				if (key_actions[i].group) draw_group(rows, key_actions[i].group);
				draw_key(rows, KeyAction(i));
			}
			break;
	}
	list.PopClipRect();
	const float height = rows.y + scroll - rows.start.y;
	const float visible_height = rows.end.y - rows.start.y;
	const float max_scroll = std::max(height - visible_height, 0.0f);
	if (!choice) scroll -= ImGui::GetIO().MouseWheel * 2.0f * row_height * scale;
	scroll = std::clamp(scroll, 0.0f, max_scroll);
	if (max_scroll > 0.0f)
	{
		const float bar_height = visible_height * visible_height / height;
		const float bar_start = rows.start.y + (visible_height - bar_height) * scroll / max_scroll;
		list.AddRectFilled(ImVec2(end.x - 12.0f * scale, bar_start), ImVec2(end.x - 6.0f * scale, bar_start + bar_height), dim_color, 3.0f * scale);
	}
	if (page == Page::Controls) draw_line(list, *context.ui.text, 25.0f * scale, ImVec2(rows.start.x, end.y - 34.0f * scale), message.empty() ? dim_color : title_color, message.empty() ? "Click on a key to change it. A right click removes it." : message, Alignment::Left, rows.end.x - rows.start.x);
	// not for every step of a slider
	if (has_changed && !dragged)
	{
		context.save_settings();
		has_changed = false;
	}
}
} // namespace app
