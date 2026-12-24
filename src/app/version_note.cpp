#include "app/version_note.hpp"

#include <algorithm>
#include <string>

#include <imgui.h>

#include "app/menu_screen.hpp"
#include "app/product.hpp"
#include "app/stage.hpp"

namespace app
{
bool draw_version_note(MenuContext& context, bool may_restart)
{
	constexpr ImU32 back_color = IM_COL32(32, 25, 17, 240);
	constexpr ImU32 border_color = IM_COL32(110, 80, 40, 255);
	constexpr ImU32 button_color = IM_COL32(150, 100, 40, 255);
	constexpr ImU32 hovered_color = IM_COL32(190, 130, 55, 255);
	constexpr ImU32 text_color = IM_COL32(235, 225, 205, 255);
	constexpr ImU32 dim_color = IM_COL32(170, 158, 138, 255);
	constexpr ImU32 news_color = IM_COL32(255, 224, 153, 255);
	constexpr float line_height = 34.0f;
	constexpr float text_size = 25.0f;
	constexpr float padding = 14.0f;
	ImFont& font = *context.ui.text;
	ImDrawList& list = *ImGui::GetForegroundDrawList();
	const ImVec2 screen = ImGui::GetIO().DisplaySize;
	const float scale = screen.y / Stage::height;
	const float size = text_size * scale;
	const auto measure = [&](const std::string& text) { return font.CalcTextSizeA(size, 100000.0f, 0.0f, text.c_str()).x; };

	const std::string version = std::string(product_name) + " " + product_version;
	const Updates::Status status = context.updates ? context.updates->get_status() : Updates::Status();
	const bool has_button = status.can_install && may_restart;
	const std::string button = "Restart now to update";
	const std::string automatic = "Update automatically";
	const float box_size = 20.0f * scale;
	const float gap = 24.0f * scale;
	// in one line, so that it stays a note
	float width = measure(version);
	if (context.updates) width += gap + box_size + 8.0f * scale + measure(automatic);
	if (!status.text.empty()) width += gap + measure(status.text);
	if (has_button) width += gap + measure(button) + 2.0f * padding * scale;
	const ImVec2 start(60.0f * scale, screen.y - (62.0f + line_height + 2.0f * padding) * scale);
	const ImVec2 end(start.x + width + 2.0f * padding * scale, start.y + (line_height + 2.0f * padding) * scale);
	const float middle = (start.y + end.y) / 2.0f;
	list.AddRectFilled(start, end, back_color, 10.0f * scale);
	list.AddRect(start, end, status.can_install ? hovered_color : border_color, 10.0f * scale, 0, 1.5f * scale);
	float x = start.x + padding * scale;
	draw_line(list, font, size, ImVec2(x, middle), text_color, version);
	x += measure(version) + gap;
	const bool is_clicked = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
	if (context.updates)
	{
		const float label_width = box_size + 8.0f * scale + measure(automatic);
		const bool is_hovered = is_mouse_in(ImVec2(x, start.y), ImVec2(x + label_width, end.y));
		const ImVec2 box(x, middle - box_size / 2.0f);
		list.AddRect(box, ImVec2(box.x + box_size, box.y + box_size), is_hovered ? text_color : dim_color, 3.0f * scale, 0, 1.5f * scale);
		if (context.updates->is_automatic()) list.AddRectFilled(ImVec2(box.x + 5.0f * scale, box.y + 5.0f * scale), ImVec2(box.x + box_size - 5.0f * scale, box.y + box_size - 5.0f * scale), news_color, 2.0f * scale);
		draw_line(list, font, size, ImVec2(x + box_size + 8.0f * scale, middle), is_hovered ? text_color : dim_color, automatic);
		if (is_hovered && is_clicked)
		{
			context.settings.updates_automatically = !context.updates->is_automatic();
			context.updates->set_automatic(context.settings.updates_automatically);
			context.save_settings();
		}
		x += label_width + gap;
	}
	if (!status.text.empty())
	{
		draw_line(list, font, size, ImVec2(x, middle), news_color, status.text);
		x += measure(status.text) + gap;
	}
	if (!has_button) return false;
	const ImVec2 button_start(x, start.y + 7.0f * scale);
	const ImVec2 button_end(x + measure(button) + 2.0f * padding * scale, end.y - 7.0f * scale);
	const bool is_hovered = is_mouse_in(button_start, button_end);
	list.AddRectFilled(button_start, button_end, is_hovered ? hovered_color : button_color, 6.0f * scale);
	draw_line(list, font, size, ImVec2((button_start.x + button_end.x) / 2.0f, middle), text_color, button, Alignment::Middle);
	return is_hovered && is_clicked;
}
} // namespace app
