#pragma once

#include <string_view>

#include "app/menu_screen.hpp"
#include "app/viewer.hpp"

namespace app
{
// what the program begins with
class MainMenu : public Viewer
{
public:
	explicit MainMenu(MenuContext& context) : sounds(context.sounds), screen(context)
	{
		screen.open(MenuScreen::Page::Main);
		sounds.load_bank(music_bank);
		sounds.post("TitleScreen_Start");
	}
	~MainMenu() override
	{
		sounds.stop_all(0.0f);
		sounds.unload_bank(music_bank);
	}
	MainMenu(const MainMenu&) = delete;
	MainMenu& operator=(const MainMenu&) = delete;

	void update(const vkte::EventHandler&, float) override { screen.update(); }
	render::View get_view(vk::Extent2D) const override { return {}; }
	void draw_debug_ui() override {}
	void draw_overlay() override
	{
		if (const MenuScreen::Action next = screen.draw(); next.kind != MenuScreen::Action::Kind::None) action = next;
	}
	bool is_over() const override { return action.kind != MenuScreen::Action::Kind::None; }
	const MenuScreen::Action& get_action() const { return action; }

private:
	static constexpr std::string_view music_bank = "MU_TitleScreen";

	SoundPlayer& sounds;
	MenuScreen screen;
	MenuScreen::Action action;
};
} // namespace app
