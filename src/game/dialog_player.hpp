#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "world/dialogs.hpp"

namespace game
{
// Goes through the lines of a dialog. The time is that of the game.
class DialogPlayer
{
public:
	// what the dialog needs from the game; the names of flags are those in the lines
	struct Flags
	{
		std::function<bool(const std::string&)> is_set;
		std::function<void(const std::string&, bool)> set;
		// may be empty if nobody can
		std::function<bool()> can_read_minds = {};
	};

	// the first line begins at once
	DialogPlayer(world::Dialog dialog, Flags flags);

	void tick(float seconds);
	// takes one of the choices
	void choose(std::size_t choice);
	// goes on without waiting for the end of the line
	void skip();
	// the story may rely on how long a scene takes
	bool can_skip() const { return line && (dialog.can_skip_pauses || !get_line().text.empty()); }

	const world::Dialog& get_dialog() const { return dialog; }
	bool is_over() const { return !line; }
	// what is being said, or what was said last while the player chooses; not if it is over
	const world::Dialog::Line& get_line() const { return dialog.lines[*line]; }
	// since the line began
	float get_line_seconds() const { return line_seconds; }
	// what the player can say now, among the lines; empty while somebody talks
	const std::vector<std::size_t>& get_choices() const { return choices; }
	// what somebody does now, in lower case; empty for nothing special
	std::string find_animation(const std::string& speaker) const;
	// How somebody moves the lips now, in lower case, and for how many seconds already; empty for nobody who talks.
	std::pair<std::string, float> find_face(const std::string& speaker) const;
	// nullptr if the line has none
	const world::Dialog::Camera* find_camera() const;
	// where the camera is on its way to, and how far it is; nullptr if it stays
	std::pair<const world::Dialog::Camera*, float> find_next_camera() const;

	// How black the picture is, from 0 to 1.
	float get_darkness() const;
	// What has become due since the last call. If a line is skipped, everything that lasts still happens.
	std::vector<world::Dialog::Action> take_actions() { return std::exchange(due_actions, {}); }

private:
	world::Dialog dialog;
	Flags flags;
	std::optional<std::size_t> line;
	float line_seconds = 0.0f;
	std::vector<std::size_t> choices;
	std::vector<world::Dialog::Action> due_actions;
	// of those of the line
	std::size_t done_action_count = 0;

	bool is_possible(const world::Dialog::Line& candidate) const;
	// what comes after a line, or what it begins with
	void go_on(const std::vector<std::size_t>& candidates);
	void begin(std::size_t next);
	void collect_actions();
	// before the line is left
	void finish_actions();
};

// how long it takes to say a line
float get_duration(const world::Dialog::Line& line);
} // namespace game
