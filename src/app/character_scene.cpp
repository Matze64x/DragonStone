#include "app/character_scene.hpp"

#include <cmath>
#include <exception>
#include <numbers>
#include <unordered_map>

#include <spdlog/spdlog.h>

#include "formats/text.hpp"

namespace app
{
CharacterScene::CharacterScene(const std::vector<world::Character>& characters, model::CharacterLibrary& library, render::Renderer& renderer)
{
	std::unordered_map<std::string, uint32_t> renderer_models;
	for (const world::Character& character : characters)
	{
		Shown& next = shown.emplace_back(Shown{.last_position = character.position, .position = character.position});
		if (character.model_file.empty()) continue;
		try
		{
			next.model = library.load(character.model_file);
			const auto [renderer_model, is_new] = renderer_models.try_emplace(character.model_file);
			if (is_new) renderer_model->second = renderer.add_model(next.model->model);
			next.view.emplace(next.model, renderer_model->second);
		}
		catch (const std::exception& e)
		{
			spdlog::warn("{}: {}", character.model_file, e.what());
		}
	}
}

std::vector<std::shared_ptr<const sim::AnimationTimes>> CharacterScene::get_animation_times() const
{
	std::unordered_map<const model::AnimationSet*, std::shared_ptr<const sim::AnimationTimes>> known;
	std::vector<std::shared_ptr<const sim::AnimationTimes>> all;
	for (const Shown& character : shown)
	{
		std::shared_ptr<const sim::AnimationTimes>& next = all.emplace_back();
		if (!character.model) continue;
		std::shared_ptr<const sim::AnimationTimes>& times = known[character.model->animations.get()];
		if (!times)
		{
			const std::shared_ptr<sim::AnimationTimes> result = std::make_shared<sim::AnimationTimes>();
			for (const model::Animation& animation : character.model->animations->get_animations()) result->try_emplace(formats::to_lower(animation.get_name()), animation.get_duration());
			times = result;
		}
		next = times;
	}
	return all;
}

void CharacterScene::remember(const sim::Characters& characters)
{
	for (std::size_t i = 0; i < shown.size(); i++)
	{
		const sim::CharacterState& state = characters.get_state(i);
		shown[i].last_position = state.position;
		shown[i].last_yaw = state.yaw;
	}
}

void CharacterScene::update(const sim::Characters& characters, float part, float seconds, glm::vec3 camera_position)
{
	// further than that in a moment, it didn't walk
	constexpr float max_step = 1.0f;
	for (std::size_t i = 0; i < shown.size(); i++)
	{
		Shown& character = shown[i];
		const sim::CharacterState& state = characters.get_state(i);
		const world::Character& source = characters.get_source(i);
		character.position = glm::distance(character.last_position, state.position) < max_step ? glm::mix(character.last_position, state.position, part) : state.position;
		character.yaw = character.last_yaw + std::remainder(state.yaw - character.last_yaw, 2.0f * std::numbers::pi_v<float>) * part;
		character.is_visible = character.view && !state.is_dead && glm::distance(camera_position, character.position) < source.max_distance;
		if (character.is_visible) character.view->update({.speed = state.speed, .walking_speed = source.walking_speed, .running_speed = source.running_speed, .animation = state.animation, .animation_start = state.animation_tick}, seconds);
	}
}

void CharacterScene::add_instances(std::vector<render::ModelInstance>& instances) const
{
	for (const Shown& character : shown)
	{
		if (character.is_visible) instances.push_back(character.view->get_instance(character.position, character.yaw));
	}
}
} // namespace app
