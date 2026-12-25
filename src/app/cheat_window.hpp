#pragma once

#include <array>
#include <cstddef>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <imgui.h>

#include "app/game_ui.hpp"
#include "formats/game_files.hpp"
#include "game/game.hpp"
#include "world/triggers.hpp"

namespace app
{
// For looking at the game without playing it through: goes to every level, and changes the hero. It is ours, so it doesn't look like the original's windows.
class CheatWindow
{
public:
	struct Travel
	{
		world::Episode episode = world::Episode::EgoDraconis;
		game::LevelRequest place;
	};
	// what can't be done while a frame is drawn
	struct Requests
	{
		std::optional<Travel> travel;
		std::optional<std::size_t> lighting;
	};
	// whether effects are shown as they are in the original, to compare them
	bool shows_original_effects() const { return has_original_effects; }
	// Hides the mouse from what is below the window, as long as it exists.
	class MouseGuard
	{
	public:
		explicit MouseGuard(bool is_active);
		~MouseGuard() { ImGui::GetIO().MousePos = position; }
		MouseGuard(const MouseGuard&) = delete;
		MouseGuard& operator=(const MouseGuard&) = delete;

	private:
		ImVec2 position;
	};

	// the files have to outlive it
	explicit CheatWindow(const formats::GameFiles& files) : files(files) {}

	bool is_open() const { return opened; }
	void set_open(bool is_open) { opened = is_open; }
	// while ImGui's frame is made
	MouseGuard guard_mouse() const;
	// While ImGui's frame is made. Without a game, one can only go somewhere, which begins a new one.
	Requests draw(const GameUi& ui, const std::string& key, game::Game* game, std::span<const std::string> lightings, std::size_t current_lighting);

private:
	bool has_original_effects = false;
	struct Level
	{
		std::string directory;
		// for the player, such as "Broken Valley / BV_Chapel"
		std::string title;
		world::Episode episode = world::Episode::EgoDraconis;
	};

	const formats::GameFiles& files;
	bool opened = false;
	ImVec2 corner{0.0f, 0.0f};
	ImVec2 end{0.0f, 0.0f};
	// these are found when it is opened for the first time
	std::vector<Level> levels;
	std::map<world::Episode, world::Triggers> triggers;
	std::size_t level = 0;
	std::string place;
	std::array<char, 64> level_filter{};
	std::array<char, 64> place_filter{};
	std::array<char, 64> item_filter{};
	std::string item;
	int item_amount = 1;
	int hero_level = 0;
	std::array<float, 3> coordinates{};
	std::array<char, 64> command_filter{};
	std::string command;
	// of the game with this story
	std::vector<std::string> commands;
	std::optional<world::Episode> command_episode;

	void find_levels();
	void draw_travel(const game::Game* game, Requests& requests);
	void draw_hero(game::Game& game);
	void draw_items(game::Game& game);
	void draw_story(game::Game& game);
	void draw_world(game::Game& game, std::span<const std::string> lightings, std::size_t current_lighting, Requests& requests);
};
} // namespace app
