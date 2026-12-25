#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "app/game_ui.hpp"
#include "app/cheat_window.hpp"
#include "app/key_bindings.hpp"
#include "app/options_panel.hpp"
#include "app/save_list.hpp"
#include "app/save_store.hpp"
#include "app/settings.hpp"
#include "app/sound_player.hpp"
#include "app/updates.hpp"
#include "render/renderer.hpp"
#include "world/episode.hpp"

namespace app
{
// what the menus need from the program
struct MenuContext
{
	const GameUi& ui;
	SaveStore saves;
	Settings settings;
	std::filesystem::path settings_path;
	// null if there are none for this program
	Updates* updates = nullptr;
	SoundPlayer& sounds;
	render::Renderer& renderer;
	KeyBindings& keys;
	CheatWindow& cheats;
	// of the last time, if the program couldn't tell the player about it
	std::optional<std::filesystem::path> crash_report;

	// what has been changed; if it can't be written, it only lasts until the end
	void save_settings() const;
};

// The menu of the original: iron bars that slide out of a pillar. It is the main menu, and in front of a game the one for that.
class MenuScreen
{
public:
	enum class Page
	{
		Main,
		// while a game goes on, and after the player has died
		Pause,
		End,
		Load,
		Save,
		// ask before something is lost
		Overwrite,
		Delete,
		// to choose a hero for the game of others
		Join,
		// to let others into this one
		Together,
		// asks before a guest has to go
		Remove,
		Options,
		// next to these, there is an OptionsPanel
		Graphics,
		Sound,
		Controls
	};
	struct Action
	{
		enum class Kind
		{
			None,
			Resume,
			Save,
			Begin,
			Load,
			// into the game at this address, with the hero of the saved game
			Join,
			Open,
			Close,
			// a guest
			Remove,
			// back to the main menu
			Leave,
			Quit,
			InstallUpdate
		};

		Kind kind = Kind::None;
		world::Episode episode = world::Episode::EgoDraconis;
		// which one; to save, none means a new one
		std::filesystem::path save;
		// of a new game; the usual one if there is none
		std::optional<game::LevelRequest> place;
		std::string address = {};
		// the number and name of the guest
		std::pair<uint32_t, std::string> guest = {};
	};
	// who plays along
	struct Together
	{
		bool is_open = false;
		// in the game of somebody else
		bool is_guest = false;
		std::vector<std::string> lines = {};
		// whom this player can remove, with their numbers
		std::vector<std::pair<uint32_t, std::string>> guests = {};
	};

	explicit MenuScreen(MenuContext& context) : context(context), saves(context), options(context) {}

	void open(Page page);
	// Once per frame, before it is drawn.
	void update();
	// While ImGui's frame is made. Returns what the player has chosen.
	Action draw(bool can_save, const Together& together);
	Action draw() { return draw(false, {}); }
	// shown on the main page until another one is opened, such as why a game has ended
	void set_notice(std::string text) { notice = std::move(text); }

private:
	struct Button
	{
		std::string text;
		// another page, or something for whoever shows the menu
		std::optional<Page> page;
		Action action;
		bool is_enabled = true;
		// it is about the saved game that is selected
		bool needs_save = false;
		bool deletes = false;
		bool resets_keys = false;
		bool shows_report = false;
	};

	MenuContext& context;
	SaveList saves;
	OptionsPanel options;
	// the last one is shown, the others are where it goes back to
	std::vector<Page> pages;
	std::vector<Button> buttons;
	float seconds = 0.0f;
	std::string notice;
	// for whom there are buttons, and who is meant by the question
	std::vector<std::pair<uint32_t, std::string>> guests;
	std::pair<uint32_t, std::string> asked_guest;
	// as it is typed
	std::array<char, 128> address{};
	std::array<char, 64> player_name{};
	std::optional<std::size_t> selected;
	// in the last frame
	std::optional<std::size_t> last_selected;

	bool shows_saves() const;
	void show_page();
	void go_back();
	Action choose(const Button& button);
	// whether an OptionsPanel is shown
	bool shows_options() const;
	void draw_backdrop() const;
	void draw_join_fields();
	void draw_together(const Together& together) const;
	std::optional<std::size_t> draw_buttons();
};

// what is shown while a level is loaded
void draw_loading_screen(const GameUi& ui);
void set_fullscreen(bool is_fullscreen);
} // namespace app
