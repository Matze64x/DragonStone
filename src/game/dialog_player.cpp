#include "game/dialog_player.hpp"

#include <algorithm>
#include <utility>

#include "formats/text.hpp"

namespace game
{
float get_duration(const world::Dialog::Line& line)
{
	constexpr std::string_view face_start = "FACE_";
	constexpr float pause = 0.3f;
	constexpr float characters_per_second = 15.0f;
	constexpr float min_seconds = 1.5f;
	if (line.voice_seconds > 0.0f) return line.voice_seconds + pause;
	float duration = 0.0f;
	// the lips move as long as somebody talks
	for (const world::Dialog::Animation& animation : line.animations)
	{
		if (animation.name.starts_with(face_start)) duration = std::max(duration, animation.start + animation.length);
	}
	if (duration > 0.0f) return duration + pause;
	if (line.text.empty()) return 0.0f;
	return std::max(float(line.text.size()) / characters_per_second, min_seconds);
}

DialogPlayer::DialogPlayer(world::Dialog dialog, Flags flags) : dialog(std::move(dialog)), flags(std::move(flags))
{
	go_on(this->dialog.beginnings);
}

bool DialogPlayer::is_possible(const world::Dialog::Line& candidate) const
{
	return std::ranges::all_of(candidate.needed_flags, flags.is_set) && std::ranges::none_of(candidate.forbidden_flags, flags.is_set);
}

void DialogPlayer::go_on(const std::vector<std::size_t>& candidates)
{
	choices.clear();
	for (const std::size_t candidate : candidates)
	{
		if (!is_possible(dialog.lines[candidate])) continue;
		if (!dialog.lines[candidate].is_choice) return begin(candidate);
		choices.push_back(candidate);
	}
	if (choices.empty()) line.reset();
	// nobody is there to choose
	else if (dialog.is_automated) begin(choices.front());
}

void DialogPlayer::begin(std::size_t next)
{
	line = next;
	line_seconds = 0.0f;
	choices.clear();
	// a copy of the flags isn't needed, as the lines never change
	for (const std::string& flag : dialog.lines[next].set_flags) flags.set(flag, true);
	for (const std::string& flag : dialog.lines[next].cleared_flags) flags.set(flag, false);
}

void DialogPlayer::tick(float seconds)
{
	// lines without a text only change flags, and could lead back to each other
	constexpr int max_lines = 20;
	line_seconds += seconds;
	for (int i = 0; i < max_lines && line && choices.empty() && line_seconds >= get_duration(get_line()); i++) skip();
}

void DialogPlayer::skip()
{
	if (!line || !choices.empty()) return;
	const world::Dialog::Line& last = get_line();
	if (last.is_end) line.reset();
	else go_on(last.next);
}

void DialogPlayer::choose(std::size_t choice)
{
	if (!line || choice >= choices.size()) return;
	const world::Dialog::Line& chosen = dialog.lines[choices[choice]];
	begin(choices[choice]);
	// the player has already read it
	if (chosen.is_end) line.reset();
	else go_on(chosen.next);
}

std::string DialogPlayer::find_animation(const std::string& speaker) const
{
	if (!line || !choices.empty()) return {};
	const world::Dialog::Animation* current = nullptr;
	for (const world::Dialog::Animation& animation : get_line().animations)
	{
		if (animation.is_layered || animation.speaker != speaker || animation.start > line_seconds) continue;
		if (animation.length <= 0.0f || line_seconds < animation.start + animation.length) current = &animation;
	}
	return current ? formats::to_lower(current->name) : std::string();
}

const world::Dialog::Camera* DialogPlayer::find_camera() const
{
	if (!line || get_line().cameras.empty()) return nullptr;
	const std::vector<world::Dialog::Camera>& cameras = get_line().cameras;
	const world::Dialog::Camera* current = &cameras.front();
	for (const world::Dialog::Camera& camera : cameras)
	{
		if (camera.start <= line_seconds) current = &camera;
	}
	return current;
}
} // namespace game
