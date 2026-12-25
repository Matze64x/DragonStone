#include "app/character_view.hpp"

#include <algorithm>
#include <cmath>
#include <string_view>
#include <numbers>
#include <utility>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

namespace app
{
namespace
{
constexpr float meters_per_unit = 0.01f;
constexpr float fade_duration = 0.15f;
// a short drop, such as from a stair, isn't worth another animation
constexpr float fall_delay = 0.18f;

model::Pose mix(const model::Pose& first, const model::Pose& second, float part)
{
	model::Pose pose = second;
	pose.translation = glm::mix(first.translation, second.translation, part);
	pose.rotation = glm::slerp(first.rotation, second.rotation, part);
	pose.scale = glm::mix(first.scale, second.scale, part);
	return pose;
}
} // namespace

CharacterView::CharacterView(std::shared_ptr<const model::CharacterModel> source, uint32_t renderer_model) : source(std::move(source)), renderer_model(renderer_model), last_poses(this->source->model.get_poses())
{
	update({}, 0.0f);
	was_alive = false;
	cues.clear();
}

const CharacterView::Clip& CharacterView::get_clip(const std::string& name)
{
	const auto [clip, is_new] = clips.try_emplace(name);
	if (!is_new) return clip->second;
	clip->second.animation = source->animations->find(name);
	if (!clip->second.animation && dialog_animations) clip->second.animation = dialog_animations->find(name);
	if (clip->second.animation) clip->second.nodes = clip->second.animation->find_nodes(source->model);
	return clip->second;
}

void CharacterView::set_dialog_animations(std::shared_ptr<const model::AnimationSet> animations)
{
	if (animations == dialog_animations) return;
	dialog_animations = std::move(animations);
	clips.clear();
}

void CharacterView::move_face(const Motion& motion, float seconds, std::vector<model::Pose>& poses)
{
	constexpr float change_seconds = 0.12f;
	const bool talks = !motion.face.empty() && get_clip(motion.face).animation;
	if (talks)
	{
		face = motion.face;
		face_seconds = motion.face_seconds;
	}
	face_part = std::clamp(face_part + (talks ? seconds : -seconds) / change_seconds, 0.0f, 1.0f);
	const Clip& clip = get_clip(face);
	if (face_part <= 0.0f || !clip.animation) return;
	std::vector<model::Pose> moved = poses;
	clip.animation->apply(std::min(face_seconds, std::max(clip.animation->get_duration() - 0.001f, 0.0f)), clip.nodes, moved);
	for (std::size_t i = 0; i < poses.size(); i++) poses[i] = mix(poses[i], moved[i], face_part);
}

bool CharacterView::play(const std::string& name, uint64_t start)
{
	if (name == current && start == current_start) return true;
	if (!get_clip(name).animation) return false;
	current = name;
	current_start = start;
	current_seconds = 0.0f;
	cues.push_back({.name = name, .is_animation = true});
	fade_poses = last_poses;
	fade_seconds = 0.0f;
	return true;
}

bool CharacterView::is_over()
{
	const Clip& clip = get_clip(current);
	return !clip.animation || current_seconds >= clip.animation->get_duration();
}

bool CharacterView::play_variant(const std::string& name, const std::string& ending)
{
	return (!ending.empty() && play(name + ending)) || play(name);
}

float CharacterView::choose(const Motion& motion)
{
	if (motion.is_dead)
	{
		if (play(motion.animation, motion.animation_start) && !was_alive)
		{
			current_seconds = get_clip(current).animation->get_duration();
			cues.clear();
		}
		return 1.0f;
	}
	was_alive = true;
	// a blow comes before everything else
	if (!motion.ending.empty() && !motion.animation.empty() && play(motion.animation, motion.animation_start)) return 1.0f;
	// to the side
	if (motion.animation.starts_with("jump_") && play(motion.animation, motion.animation_start)) return 1.0f;
	const bool is_moving = motion.speed > 0.1f;
	if (motion.is_dragon)
	{
		if (!motion.animation.empty() && play(motion.animation, motion.animation_start)) return 1.0f;
		// steeper than that, it dives or rises
		constexpr float steepness = 0.35f;
		constexpr float hovering_speed = 2.0f;
		const float speed = std::max(std::hypot(motion.speed, motion.vertical_speed), 0.1f);
		if (speed < hovering_speed) play("Still");
		else if (motion.forwards > 0.3f && motion.vertical_speed < -speed * steepness) play("F_Dive");
		else if (motion.vertical_speed > speed * steepness) play(motion.forwards > 0.3f ? "F_Rise" : "Still");
		else if (motion.forwards < -0.3f) play("B_Normal");
		else if (std::abs(motion.sideways) > std::abs(motion.forwards)) play(motion.sideways > 0.0f ? "R_Normal" : "L_Normal");
		else if (!play("F_Normal")) play("Fly_01");
		return 1.0f;
	}
	if (motion.swims)
	{
		play(is_moving ? "Swim_F" : "Swim_Still");
		return 1.0f;
	}
	if (!motion.is_on_ground)
	{
		const bool jumps = motion.vertical_speed > 1.0f;
		if (jumps && (was_on_ground || was_swimming))
		{
			constexpr float high_speed = 11.0f;
			if (motion.vertical_speed > high_speed) play(is_moving ? "Jump_F" : "Jump_Static");
			else play(is_moving ? "Jump_Low_F" : "Jump_Low_Static");
		}
		else if (motion.air_seconds > fall_delay && !(current.starts_with("Jump") && !is_over())) play("Fall");
		return 1.0f;
	}
	if (is_moving)
	{
		const bool runs = motion.speed > (motion.running_speed + motion.walking_speed) / 2.0f;
		// some can only do one of them
		if (!play_variant(runs ? "Move_F_Fast" : "Move_F_Normal", motion.ending)) play_variant(runs ? "Move_F_Normal" : "Move_F_Fast", motion.ending);
		return std::clamp(motion.speed / std::max(runs ? motion.running_speed : motion.walking_speed, 0.1f), 0.5f, 1.5f);
	}
	if (!motion.animation.empty() && play(motion.animation, motion.animation_start)) return 1.0f;
	if (current == "Fall" && play("T_Land")) return 1.0f;
	if (current != "T_Land" || is_over()) play_variant("Still", motion.ending);
	return 1.0f;
}

void CharacterView::update(const Motion& motion, float seconds)
{
	const float rate = choose(motion);
	was_on_ground = motion.is_on_ground;
	was_swimming = motion.swims;
	const float last_seconds = current_seconds;
	current_seconds += seconds * rate;
	if (const Clip& clip = get_clip(current); clip.animation) add_sounds(*clip.animation, last_seconds, motion.is_dead);
	fade_seconds += seconds;
	std::vector<model::Pose> poses = source->model.get_poses();
	if (const Clip& clip = get_clip(current); clip.animation && motion.is_dead) current_seconds = std::min(current_seconds, std::max(clip.animation->get_duration() - 0.001f, 0.0f));
	if (const Clip& clip = get_clip(current); clip.animation) clip.animation->apply(current_seconds, clip.nodes, poses);
	if (fade_seconds < fade_duration && fade_poses.size() == poses.size())
	{
		const float part = fade_seconds / fade_duration;
		for (std::size_t i = 0; i < poses.size(); i++) poses[i] = mix(fade_poses[i], poses[i], part);
	}
	last_poses = poses;
	move_face(motion, seconds, poses);
	node_places = source->model.place_nodes(poses);
}

void CharacterView::add_sounds(const model::Animation& animation, float last_seconds, bool is_dead)
{
	constexpr std::string_view sound_start = "s=";
	const float duration = animation.get_duration();
	if (duration <= 0.0f || (is_dead && last_seconds >= duration)) return;
	for (const model::Animation::Event& event : animation.get_events())
	{
		if (!event.text.starts_with(sound_start)) continue;
		// how often its moment has come, as the animation is repeated
		const auto count = [&](float time) { return std::floor((time - event.time) / duration); };
		if (count(current_seconds) > count(last_seconds)) cues.push_back({.name = event.text.substr(sound_start.size()), .is_animation = false});
	}
}

render::ModelInstance CharacterView::get_instance(glm::vec3 position, float yaw) const
{
	// the models look against the second axis
	const glm::mat4 transform = glm::rotate(glm::translate(glm::mat4(1.0f), position), std::numbers::pi_v<float> - yaw, glm::vec3(0.0f, 0.0f, 1.0f));
	return {.model = renderer_model, .transform = glm::scale(transform, glm::vec3(meters_per_unit)), .nodes = node_places};
}
} // namespace app
