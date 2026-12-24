#pragma once

#include <cstddef>
#include <optional>
#include <string>

#include <imgui.h>

#include "app/key_bindings.hpp"

namespace app
{
struct MenuContext;

// The left side of the menu on the pages with options. What is changed there counts at once.
class OptionsPanel
{
public:
	enum class Page
	{
		Graphics,
		Sound,
		Controls
	};

	explicit OptionsPanel(MenuContext& context) : context(context) {}

	void open(Page page);
	// While ImGui's frame is made, left of the given place.
	void draw(float right, float scale);
	// The next key belongs to an action, so it doesn't do anything else. Also in the frame in which it was pressed.
	bool is_choosing_key() const { return choice.has_value(); }
	void stop_choosing();
	void reset_keys();

private:
	struct Choice
	{
		KeyAction action = KeyAction::Menu;
		std::size_t index = 0;
	};

	MenuContext& context;
	Page page = Page::Graphics;
	std::optional<Choice> choice;
	float scroll = 0.0f;
	// of the row whose slider is moved
	std::optional<int> dragged;
	bool has_changed = false;
	// what the last key was taken from
	std::string message;

	// where the next row is, and its places
	struct Rows
	{
		ImDrawList& list;
		ImVec2 start;
		ImVec2 end;
		float scale = 1.0f;
		float y = 0.0f;
		int number = 0;
	};

	bool is_row_visible(const Rows& rows) const;
	void draw_group(Rows& rows, const char* title) const;
	void draw_switch(Rows& rows, const char* title, bool& value);
	void draw_slider(Rows& rows, const char* title, float& value, float min, float max);
	void draw_key(Rows& rows, KeyAction action);
	void keep();
};
} // namespace app
