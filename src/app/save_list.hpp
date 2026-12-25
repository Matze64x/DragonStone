#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include <imgui.h>

namespace app
{
struct MenuContext;

// "World/BrokenValley_2/Main" becomes "Broken Valley 2"; the parts of a region have their own names
std::string describe_place(const std::string& level_directory);

// The saved games in the menu, from the newest to the oldest one, with a picture of the one that is selected.
class SaveList
{
public:
	explicit SaveList(MenuContext& context) : context(context) {}

	// looks again at what there is, and selects the newest one
	void open();
	// Loads the picture. Not while a frame is drawn.
	void update();
	// Left of the given place, with the scale of the menu. Returns whether the selected one was clicked twice; without input, it can only be looked at.
	bool draw(float right, float scale, bool has_input);

	// null if there are none
	const std::filesystem::path* get_selected() const { return selected < entries.size() ? &entries[selected].path : nullptr; }
	bool can_load() const { return selected < entries.size() && entries[selected].is_valid; }

private:
	struct Entry
	{
		std::filesystem::path path;
		std::string time;
		// what kind of saved game it is, and where the players were
		std::string text;
		bool is_valid = false;
		// those that nobody has seen aren't read yet
		bool is_read = false;
	};
	struct Shown
	{
		std::filesystem::path path;
		// 0 if it has no picture
		uint64_t id = 0;
		float width = 0.0f;
		float height = 0.0f;
	};

	MenuContext& context;
	std::vector<Entry> entries;
	std::size_t selected = 0;
	// the upper one of those that can be seen
	std::size_t first = 0;
	std::optional<Shown> shown;

	static void read(Entry& entry);
	void select(std::size_t next);
};
} // namespace app
