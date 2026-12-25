#pragma once

#include <string>
#include <string_view>
#include <utility>

#include "app/menu_screen.hpp"
#include "app/viewer.hpp"

namespace app
{
// what the program begins with
class MainMenu : public Viewer
{
public:
	// the notice tells why the last game is over, if the player didn't want that
	explicit MainMenu(MenuContext& context, std::string notice = {}) : context(context), sounds(context.sounds), screen(context)
	{
		screen.open(MenuScreen::Page::Main);
		screen.set_notice(std::move(notice));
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

	void update(const vkte::EventHandler&, float) override
	{
		if (context.keys.was_pressed(KeyAction::Cheats)) context.cheats.set_open(!context.cheats.is_open());
		screen.update();
	}
	render::View get_view(vk::Extent2D) const override { return {}; }
	void draw_debug_ui() override {}
	void draw_overlay() override
	{
		{
			const CheatWindow::MouseGuard guard = context.cheats.guard_mouse();
			if (const MenuScreen::Action next = screen.draw(); next.kind != MenuScreen::Action::Kind::None) action = next;
		}
		const CheatWindow::Requests requests = context.cheats.draw(context.ui, context.keys.get_name(KeyAction::Cheats), nullptr, {}, 0);
		if (requests.travel) action = {.kind = MenuScreen::Action::Kind::Begin, .episode = requests.travel->episode, .save = {}, .place = requests.travel->place, .address = {}};
	}
	bool is_over() const override { return action.kind != MenuScreen::Action::Kind::None; }
	const MenuScreen::Action& get_action() const { return action; }

private:
	static constexpr std::string_view music_bank = "MU_TitleScreen";

	MenuContext& context;
	SoundPlayer& sounds;
	MenuScreen screen;
	MenuScreen::Action action;
};
} // namespace app
