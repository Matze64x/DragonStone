#include "game/dialog_player.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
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
	if (line.voice_seconds > 0.0f) return std::max(line.voice_seconds + pause, line.min_seconds);
	float duration = 0.0f;
	// the lips move as long as somebody talks
	for (const world::Dialog::Animation& animation : line.animations)
	{
		if (animation.name.starts_with(face_start)) duration = std::max(duration, animation.start + animation.length);
	}
	if (duration > 0.0f) return std::max(duration + pause, line.min_seconds);
	if (line.text.empty()) return line.min_seconds;
	return std::max({float(line.text.size()) / characters_per_second, min_seconds, line.min_seconds});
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
		if (!is_possible(dialog.lines[candidate]) || (dialog.lines[candidate].reads_mind && !(flags.can_read_minds && flags.can_read_minds()))) continue;
		if (!dialog.lines[candidate].is_choice) return begin(candidate);
		choices.push_back(candidate);
	}
	if (choices.empty()) line.reset();
	// nobody is there to choose
	else if (dialog.is_automated) begin(choices.front());
}

void DialogPlayer::collect_actions()
{
	const std::vector<world::Dialog::Action>& actions = get_line().actions;
	for (; done_action_count < actions.size() && actions[done_action_count].start <= line_seconds; done_action_count++) due_actions.push_back(actions[done_action_count]);
}

void DialogPlayer::finish_actions()
{
	if (!line) return;
	const std::vector<world::Dialog::Action>& actions = get_line().actions;
	for (; done_action_count < actions.size(); done_action_count++)
	{
		if (actions[done_action_count].kind != world::Dialog::Action::Kind::Effect) due_actions.push_back(actions[done_action_count]);
	}
}

float DialogPlayer::get_darkness() const
{
	// shorter ones are over at once
	constexpr float min_length = 0.02f;
	if (!line || !choices.empty()) return 0.0f;
	float darkness = 0.0f;
	for (const world::Dialog::Fade& fade : get_line().fades)
	{
		if (fade.start > line_seconds) break;
		const float part = fade.length < min_length ? 1.0f : std::clamp((line_seconds - fade.start) / fade.length, 0.0f, 1.0f);
		darkness = fade.is_out ? part : 1.0f - part;
	}
	return darkness;
}

void DialogPlayer::begin(std::size_t next)
{
	finish_actions();
	done_action_count = 0;
	line = next;
	line_seconds = 0.0f;
	choices.clear();
	// a copy of the flags isn't needed, as the lines never change
	for (const std::string& flag : dialog.lines[next].set_flags) flags.set(flag, true);
	for (const std::string& flag : dialog.lines[next].cleared_flags) flags.set(flag, false);
	collect_actions();
}

void DialogPlayer::tick(float seconds)
{
	// lines without a text only change flags, and could lead back to each other
	constexpr int max_lines = 20;
	line_seconds += seconds;
	if (line) collect_actions();
	for (int i = 0; i < max_lines && line && choices.empty() && line_seconds >= get_duration(get_line()); i++) skip();
}

void DialogPlayer::skip()
{
	if (!line || !choices.empty()) return;
	const world::Dialog::Line& last = get_line();
	finish_actions();
	if (last.is_end) line.reset();
	else go_on(last.next);
}

void DialogPlayer::choose(std::size_t choice)
{
	if (!line || choice >= choices.size()) return;
	const world::Dialog::Line& chosen = dialog.lines[choices[choice]];
	begin(choices[choice]);
	// the player has already read it
	finish_actions();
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

std::pair<std::string, float> DialogPlayer::find_face(const std::string& speaker) const
{
	if (!line || !choices.empty()) return {};
	for (const world::Dialog::Animation& animation : get_line().animations)
	{
		if (!animation.is_layered || animation.speaker != speaker || animation.start > line_seconds) continue;
		if (animation.length <= 0.0f || line_seconds < animation.start + animation.length) return {formats::to_lower(animation.name), line_seconds - animation.start};
	}
	return {};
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

std::pair<const world::Dialog::Camera*, float> DialogPlayer::find_next_camera() const
{
	// larger changes are cuts; in a talk, there are some between any two of them
	constexpr float max_turn = 1.5f;
	constexpr float max_turn_in_talk = 0.6f;
	constexpr float max_way_in_talk = 1.0f;
	const world::Dialog::Camera* const current = find_camera();
	if (!current || current == &get_line().cameras.back()) return {nullptr, 0.0f};
	const world::Dialog::Camera* const next = current + 1;
	const float turn = std::abs(std::remainder(next->yaw - current->yaw, 2.0f * std::numbers::pi_v<float>));
	if (next->speaker != current->speaker || next->start <= current->start || turn > (dialog.is_automated ? max_turn : max_turn_in_talk) || (!dialog.is_automated && glm::distance(next->position, current->position) > max_way_in_talk)) return {nullptr, 0.0f};
	return {next, std::clamp((line_seconds - current->start) / (next->start - current->start), 0.0f, 1.0f)};
}
} // namespace game
