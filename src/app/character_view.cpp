#include "app/character_view.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

namespace app
{
namespace
{
constexpr float meters_per_unit = 0.01f;
constexpr float fade_duration = 0.15f;
// at which the feet of the animations don't slide
constexpr float natural_run_speed = 6.0f;
constexpr float natural_walk_speed = 1.8f;
// a short drop, such as from a stair, isn't worth another animation
constexpr float fall_delay = 0.18f;
} // namespace

CharacterView::CharacterView(const formats::GameFiles& files, LevelScene& scene, const std::string& model_file, const std::string& animation_file) : source(model::load_model(files, scene.get_catalog(), model_file, scene.get_textures()))
{
	std::vector<model::Animation> animations = model::load_animations(files, animation_file);
	source.animations = std::move(animations);
	for (const model::Animation& animation : source.animations) clips.try_emplace(animation.get_name(), Clip{.animation = &animation, .nodes = animation.find_nodes(source.model)});
	last_poses = source.model.get_poses();
	play("Still");
	update({}, 0.0f);
}

void CharacterView::play(const std::string& name)
{
	if (name == current || !clips.contains(name)) return;
	current = name;
	current_seconds = 0.0f;
	fade_poses = last_poses;
	fade_seconds = 0.0f;
}

bool CharacterView::is_over() const
{
	const auto clip = clips.find(current);
	return clip == clips.end() || current_seconds >= clip->second.animation->get_duration();
}

void CharacterView::update(const sim::PlayerState& state, float seconds)
{
	const float speed = glm::length(glm::vec2(state.velocity));
	const bool is_moving = speed > 0.3f;
	float rate = 1.0f;
	if (!state.is_on_ground)
	{
		const bool jumps = state.velocity.z > 1.0f;
		if (jumps && was_on_ground) play(is_moving ? "Jump_Low_F" : "Jump_Low_Static");
		else if (state.air_seconds > fall_delay && !(current.starts_with("Jump") && !is_over())) play("Fall");
	}
	else if (is_moving)
	{
		const bool runs = speed > (natural_run_speed + natural_walk_speed) / 2.0f;
		play(runs ? "Move_F_Fast" : "Move_F_Normal");
		rate = std::clamp(speed / (runs ? natural_run_speed : natural_walk_speed), 0.5f, 1.5f);
	}
	else if (current == "Fall") play("T_Land");
	else if (current != "T_Land" || is_over()) play("Still");
	was_on_ground = state.is_on_ground;

	current_seconds += seconds * rate;
	fade_seconds += seconds;
	std::vector<model::Pose> poses = source.model.get_poses();
	if (const auto clip = clips.find(current); clip != clips.end()) clip->second.animation->apply(current_seconds, clip->second.nodes, poses);
	if (fade_seconds < fade_duration && fade_poses.size() == poses.size())
	{
		const float part = fade_seconds / fade_duration;
		for (std::size_t i = 0; i < poses.size(); i++)
		{
			poses[i].translation = glm::mix(fade_poses[i].translation, poses[i].translation, part);
			poses[i].rotation = glm::slerp(fade_poses[i].rotation, poses[i].rotation, part);
			poses[i].scale = glm::mix(fade_poses[i].scale, poses[i].scale, part);
		}
	}
	last_poses = poses;
	node_places = source.model.place_nodes(poses);
}

render::ModelInstance CharacterView::get_instance(glm::vec3 position, float yaw) const
{
	// the models look against the second axis
	const glm::mat4 transform = glm::rotate(glm::translate(glm::mat4(1.0f), position), std::numbers::pi_v<float> - yaw, glm::vec3(0.0f, 0.0f, 1.0f));
	return {.model = renderer_model, .transform = glm::scale(transform, glm::vec3(meters_per_unit)), .nodes = node_places};
}
} // namespace app
