#include "app/character_scene.hpp"

#include <cmath>
#include <exception>
#include <numbers>
#include <utility>

#include <spdlog/spdlog.h>

#include "formats/text.hpp"

namespace app
{
void CharacterScene::clear()
{
	shown.clear();
	renderer_models.clear();
	animation_times.clear();
	library.clean_up();
}

std::shared_ptr<const model::CharacterModel> CharacterScene::load(const std::string& model_file, const model::Outfit& weapons)
{
	if (model_file.empty()) return nullptr;
	try
	{
		return library.load(model_file, {}, weapons);
	}
	catch (const std::exception& e)
	{
		spdlog::warn("{}: {}", model_file, e.what());
		return nullptr;
	}
}

std::shared_ptr<const sim::AnimationTimes> CharacterScene::get_animation_times(const std::string& model_file)
{
	const std::shared_ptr<const model::CharacterModel> source = load(model_file);
	if (!source) return nullptr;
	std::shared_ptr<const sim::AnimationTimes>& times = animation_times[source->animations.get()];
	if (!times) times = std::make_shared<const sim::AnimationTimes>(sim::read_animation_times(source->animations->get_animations()));
	return times;
}

void CharacterScene::add(const world::Character& character)
{
	Shown& next = shown.emplace_back(Shown{.last_position = character.position, .position = character.position});
	dress(next, character);
}

void CharacterScene::dress(Shown& character, const world::Character& source)
{
	const std::shared_ptr<const model::CharacterModel> model = load(source.model_file, character.holds_weapons ? source.held_weapons : source.stowed_weapons);
	if (!model) return;
	const auto [renderer_model, is_new] = renderer_models.try_emplace(model.get());
	if (is_new) renderer_model->second = renderer.add_model(model->model);
	character.view.emplace(model, renderer_model->second);
}

void CharacterScene::remember(const sim::Characters& characters)
{
	for (std::size_t i = shown.size(); i < characters.get_count(); i++) add(characters.get_source(i));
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
		if (!state.is_dead && !source.held_weapons.empty() && character.holds_weapons != state.is_fighting)
		{
			character.holds_weapons = state.is_fighting;
			dress(character, source);
		}
		character.position = glm::distance(character.last_position, state.position) < max_step ? glm::mix(character.last_position, state.position, part) : state.position;
		character.yaw = character.last_yaw + std::remainder(state.yaw - character.last_yaw, 2.0f * std::numbers::pi_v<float>) * part;
		character.is_visible = character.view && state.is_on_stage && !(state.is_dead && state.animation.empty()) && glm::distance(camera_position, character.position) < source.max_distance;
		if (character.is_visible) character.view->update({.speed = state.speed, .walking_speed = source.walking_speed, .running_speed = source.running_speed, .animation = state.animation, .animation_start = state.animation_tick, .ending = state.is_fighting && !source.weapon.empty() ? "_" + source.weapon : std::string(), .is_dead = state.is_dead}, seconds);
	}
}

void CharacterScene::add_instances(std::vector<render::ModelInstance>& instances, std::optional<std::size_t> highlighted_character) const
{
	constexpr float highlight = 0.6f;
	for (std::size_t i = 0; i < shown.size(); i++)
	{
		if (!shown[i].is_visible) continue;
		instances.push_back(shown[i].view->get_instance(shown[i].position, shown[i].yaw));
		if (highlighted_character == i) instances.back().highlight = highlight;
	}
}
} // namespace app
