#pragma once

#include <algorithm>
#include <string>

#include <imgui.h>

namespace app
{
// The place that the original's windows were made for. It is in the middle of the screen, as large as possible.
struct Stage
{
	static constexpr float width = 1600.0f;
	static constexpr float height = 1200.0f;
	// some windows are a bit wider
	static constexpr float wide_width = 1740.0f;

	ImVec2 origin;
	float scale = 1.0f;

	explicit Stage(ImVec2 screen, float needed_width = width) : scale(std::min(screen.y / height, screen.x / needed_width))
	{
		origin = ImVec2((screen.x - width * scale) / 2.0f, (screen.y - height * scale) / 2.0f);
	}

	ImVec2 at(float x, float y) const { return ImVec2(origin.x + x * scale, origin.y + y * scale); }
};

enum class Alignment
{
	Left,
	Middle,
	Right
};

// One line, whose middle is at this height; it becomes smaller if there isn't enough room for it.
inline void draw_line(ImDrawList& list, ImFont& font, float size, ImVec2 place, ImU32 color, const std::string& text, Alignment alignment = Alignment::Left, float max_width = 0.0f)
{
	ImVec2 extent = font.CalcTextSizeA(size, 100000.0f, 0.0f, text.c_str());
	if (max_width > 0.0f && extent.x > max_width)
	{
		size *= max_width / extent.x;
		extent = font.CalcTextSizeA(size, 100000.0f, 0.0f, text.c_str());
	}
	const float shift = alignment == Alignment::Left ? 0.0f : alignment == Alignment::Middle ? extent.x / 2.0f : extent.x;
	list.AddText(&font, size, ImVec2(place.x - shift, place.y - extent.y / 2.0f), color, text.c_str());
}

inline bool is_mouse_in(ImVec2 start, ImVec2 end)
{
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	return mouse.x >= start.x && mouse.x < end.x && mouse.y >= start.y && mouse.y < end.y;
}
} // namespace app
