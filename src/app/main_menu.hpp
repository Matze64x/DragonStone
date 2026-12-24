#pragma once

#include "app/menu_screen.hpp"
#include "app/viewer.hpp"

namespace app
{
// what the program begins with
class MainMenu : public Viewer
{
public:
	explicit MainMenu(MenuContext& context) : screen(context) { screen.open(MenuScreen::Page::Main); }

	void update(const vkte::EventHandler&, float) override {}
	render::View get_view(vk::Extent2D) const override { return {}; }
	void draw_debug_ui() override {}
	void draw_overlay() override
	{
		if (const MenuScreen::Action next = screen.draw(); next.kind != MenuScreen::Action::Kind::None) action = next;
	}
	bool is_over() const override { return action.kind != MenuScreen::Action::Kind::None; }
	const MenuScreen::Action& get_action() const { return action; }

private:
	MenuScreen screen;
	MenuScreen::Action action;
};
} // namespace app
